"""Exercise RetroArch and the PS5 VideoOut backend with a simulated display."""
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


def section(source, start, end):
    begin = source.index(start)
    return source[begin:source.index(end, begin)]


def run_probe(binary, *args):
    # The fallback tests deliberately provoke VideoOut errors.
    run = subprocess.run([binary, *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if run.returncode:
        raise AssertionError(f"{binary.name} exited with {run.returncode}\n{run.stdout}")


def prepare_frontend(retroarch, mesa, work):
    # Stage only files touched by the two patch sets. Test incremental
    # builds too, as the port's patcher runs on every build.
    patcher = ROOT / "tools/apply-port-patches.py"
    diff = ROOT / "patches/retroarch/hdr10.patch"
    names = {name for name, *_ in runpy.run_path(str(patcher))["EDITS"]}
    names.update(re.findall(r"^--- a/(.+)$", diff.read_text(), re.MULTILINE))
    for name in names:
        (work / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(retroarch / name, work / name)
    apply = [sys.executable, patcher, work]
    subprocess.run(apply, check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["git", "apply", diff], cwd=work, check=True)
    driver = work / "gfx/drivers/vulkan.c"
    vulkan = driver.read_text()
    subprocess.run(apply, check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["git", "apply", "--reverse", "--check", diff], cwd=work, check=True)
    if vulkan != driver.read_text():
        raise RuntimeError("reapplying the port changed the Vulkan driver")
    header = (work / "gfx/common/vulkan_common.h").read_text()
    common = (work / "gfx/common/vulkan_common.c").read_text()
    display = (work / "gfx/drivers_context/khr_display_ctx.c").read_text()
    (work / "swapchain_under_test.h").write_text("\n".join([
        section(header, "enum vulkan_context_flags", "enum vk_texture_flags"),
        section(common, "bool vulkan_create_swapchain(", "bool vulkan_context_init("),
        section(display, "static bool gfx_ctx_khr_display_set_resize(",
                "/* Added by this port (patches/series, 0131)"),
    ]))
    (work / "render_under_test.h").write_text("\n".join([
        section(header, "enum vulkan_context_flags", "enum vulkan_emulated_mailbox_flags"),
        section(vulkan, "static bool ps5_set_hdr_source", "#endif"),
        section(vulkan, "static bool ps5_prepare_hdr", "static void vulkan_run_hdr_pipeline"),
    ]))
    subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-Wall", "-Werror",
                    "-I", mesa / "include", "-I", work,
                    ROOT / "tests/hdr_render_host.c", "-o", work / "test-render"], check=True)
    run_probe(work / "test-render")


def check_videoout(mesa, work):
    # Compile the production functions, Mesa's out-array implementation and
    # the same public headers RADV uses. Replace only hardware and threading.
    wsi = (mesa / "src/vulkan/wsi/wsi_common_videoout.c").read_text()
    util = (mesa / "src/vulkan/util/vk_util.h").read_text()
    (work / "wsi_under_test.h").write_text("\n".join([
        section(util, "struct __vk_outarray {", "static inline void *\n__vk_find_struct"),
        section(wsi, "#define VIDEOOUT_MAX_SETS", "#if defined(__PROSPERO__)"),
        section(wsi, "#define PS5_VIDEO_OUT_USER_SYSTEM", "static int64_t host_shown_argument"),
        section(wsi, "#define VIDEOOUT_TILED_BYTES", "static once_flag videoout_once"),
        "static int videoout_flip_rate;",
        section(wsi, "static bool\nvideoout_title_declares", "/* The refresh period"),
        section(wsi, "static const struct wsi_videoout_set *\nvideoout_find_set_locked",
                "static int64_t\nvideoout_shown_argument_locked"),
        section(wsi, "static uint32_t\nvideoout_modes(", "VKAPI_ATTR VkResult VKAPI_CALL"),
        section(wsi, "static const struct {\n   VkSurfaceFormatKHR surface;",
                "static VkResult\nvideoout_surface_get_present_modes"),
    ]))
    subprocess.run([os.getenv("CC", "cc"), "-std=gnu11", "-Wall", "-Werror",
                    "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-const-variable",
                    "-I", mesa / "include", "-I", ROOT / "src", "-I", work,
                    ROOT / "tests/hdr_host.c", "-o", work / "test-hdr"], check=True)
    metadata = ROOT / "sce_sys/param.json"
    sdr = json.loads(metadata.read_text())
    sdr["attribute"] &= ~0x20000000
    (work / "sdr.json").write_text(json.dumps(sdr))
    run_probe(work / "test-hdr", metadata, work / "sdr.json")


class VulkanHDR(unittest.TestCase):
    def test_display_changes_and_sdr_fallback(self):
        mesa = Path(os.environ.get("PS5_MESA_FORK", ROOT.parent / "PS5_Mesa")).resolve()
        retroarch = ROOT / "vendor/retroarch"
        if not mesa.is_dir() or not retroarch.is_dir():
            self.skipTest("requires PS5_Mesa and vendor/retroarch")
        with tempfile.TemporaryDirectory() as temp:
            work = Path(temp)
            prepare_frontend(retroarch, mesa, work)
            check_videoout(mesa, work)

    @unittest.skipUnless(shutil.which("spirv-val"), "requires spirv-val")
    def test_compiled_hdr_shaders(self):
        shaders = ROOT / "build/ra-conf/gfx/drivers/vulkan_shaders"
        if not (ROOT / "build/ra-conf").is_dir():
            self.skipTest("build the frontend first")
        with tempfile.TemporaryDirectory() as temp:
            for name in ("ps5_hdr.frag", "hdr_tonemap.frag", "alpha_blend.vert"):
                with self.subTest(shader=name):
                    source = shaders / f"{name}.inc"
                    words = [int(w, 16) for w in re.findall(r"0x[0-9a-fA-F]+", source.read_text())]
                    shader = Path(temp) / f"{name}.spv"
                    shader.write_bytes(struct.pack(f"<{len(words)}I", *words))
                    subprocess.run(["spirv-val", "--target-env", "vulkan1.0", shader], check=True)


if __name__ == "__main__":
    unittest.main()
