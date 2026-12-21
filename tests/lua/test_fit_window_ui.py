"""Run the actual embedded menu script on an in-memory scene.

Install the optional test dependency with "python -m pip install lupa".
The stock suite can still run the host-side checks without a Lua runtime.
"""
from pathlib import Path

import pytest

HEADER = Path(__file__).resolve().parents[2] / "src/core/fable2_fit_window_ui.h"
SCRIPT = HEADER.read_text(encoding="utf-8").split('kScript[] = R"lua(', 1)[1].split(')lua";', 1)[0]

SCENE = """
local function node(name, x, ...)
    return {name = name, ["position.x"] = x, children = {...}}
end
page = node("Contents", 30)
pages = node("Pages", 0, page)
cover = node("RightFrame", 200, node("Group", 40))
camera = node("Camera")
camera["position.z"] = -90
tint = node("Material")
tint["diffuse.r"] = 255
adapter = node("Adapter")
adapter.widescreenXPos = 900
hud = node("Hud", 900, adapter)
local layer = node("Layer", 0, cover, pages, camera, node("BackgroundTint", 0, tint), hud)
if screen == "main" then
    table.insert(layer.children, node("choosecard"))
    table.insert(layer.children, node("Foreground"))
elseif screen == "title" then
    table.insert(layer.children, node("PressStart"))
end
local scene = node("Scene", 0, layer)
updates, pageReads, markers, diagnostics = 0, 0, {}, {}
function getElement(name, e)
    if name == "Scene" then return scene end
    if name == "parent" and e == adapter then return hud end
end
function getChildren(e)
    if e == pages then pageReads = pageReads + 1 end
    return e.children
end
function getElementType(e) return e == adapter and "behavior" or "node" end
function hasAttribute(e, name) return e[name] ~= nil end
function getAttribute(e, name) return e[name] end
function setAttribute(e, name, value) e[name] = value end
function output(s)
    if s:sub(1, 12) == "[n7-layout] " then table.insert(diagnostics, s) end
    if s == "[fitwin-menu]" then table.insert(markers, updates) end
end
GUI = {}
function GUI.onUpdate(...)
    updates = updates + 1
    args = {n = select("#", ...), ...}
end
function advance(count)
    for i = 1, count do GUI.onUpdate(7, nil, 12) end
end
"""


def load_scene(screen, fast, aspect=16/9):
    lua = pytest.importorskip("lupa.lua51").LuaRuntime()
    state = lua.globals()
    state.screen = screen
    lua.execute(SCENE)
    # Use the same precision as BuildScript. In particular 16:9 loads as 1.7778.
    prefix = (f"local A, dx, moveHud, logTree, fastLayout = {aspect:.4f}, "
              f"{360 * aspect - 640:.4f}, true, false, {str(fast).lower()}")
    lua.execute(prefix + SCRIPT)
    return state


def describe_gameface_layout():
    @pytest.mark.parametrize("screen", ["main", "book"])
    def test_should_only_walk_the_pages_once_at_native_aspect(screen):
        fast = load_scene(screen, True)
        normal = load_scene(screen, False)
        initial = fast.pageReads
        assert initial == normal.pageReads > 0
        for state in (fast, normal):
            state.advance(11)
            state["__fitwin_A"] = 1.77778
            state.advance(10)
            assert state.updates == 21
            assert state.args.n == 3
            assert [state.args[i] for i in range(1, 4)] == [7, None, 12]
            assert list(state.markers.values()) == [0, 10, 20]
            assert state.page["position.x"] == pytest.approx(30, abs=0.01)
        assert fast.pageReads == initial
        assert normal.pageReads > initial

    @pytest.mark.parametrize("screen", ["main", "book"])
    def test_should_resume_normal_layout_on_resize_and_keep_tracking_after_return(screen):
        fast = load_scene(screen, True)
        normal = load_scene(screen, False)
        fast.advance(3)
        normal.advance(3)
        for aspect in (2.25, 16/9, 4/3, 16/9):
            dx = 360 * aspect - 640
            for state in (fast, normal):
                reads = state.pageReads
                state["__fitwin_A"] = aspect
                state.tint["diffuse.r"] = 0
                state.advance(1)
                assert state.pageReads > reads
                assert state.page["position.x"] == pytest.approx(30 + 1.2 * dx)
                assert state.hud["position.x"] == pytest.approx(900 + dx)
                assert state.camera["position.z"] == pytest.approx(-90 / max(1, aspect * 9/16))
                if screen == "main":
                    assert state.cover["position.x"] == pytest.approx(200 + dx)
                else:
                    assert state.cover.children[1]["position.x"] == pytest.approx(40 + 1.2 * dx)
            assert fast.page["position.x"] == normal.page["position.x"]

    @pytest.mark.parametrize("aspect", [4/3, 1.778, 2.25])
    def test_should_keep_updating_when_loaded_outside_native_tolerance(aspect):
        state = load_scene("main", True, aspect)
        reads = state.pageReads
        state.advance(2)
        assert state.pageReads > reads
        assert state.cover["position.x"] == pytest.approx(200 + 360 * aspect - 640)

    def test_should_keep_the_title_out_of_menu_video_detection():
        state = load_scene("title", True)
        state.advance(21)
        assert state.updates == 21
        assert len(state.markers) == 0


    @pytest.mark.parametrize("aspect,mode", [(16/9, "native"), (4/3, "adjusted")])
    def test_should_report_the_initial_menu_layout_once_only_when_enabled(aspect, mode):
        fast = load_scene("main", True, aspect)
        normal = load_scene("main", False, aspect)
        fast.advance(15)
        normal.advance(15)
        assert list(fast.diagnostics.values()) == [f"[n7-layout] mainmenu {mode}"]
        assert len(normal.diagnostics) == 0
