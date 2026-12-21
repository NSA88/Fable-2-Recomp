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
probe = node("NoTokensHere", 0, node("Nested", 0))
table.insert(layer.children, probe)
local scene = node("Scene", 0, layer)
searches = 0
function replacePages(x)
    page = node("Contents", x)
    pages = node("Pages", 0, page)
    layer.children[2] = pages
end
function addTokenPage(x)
    tokens = node("ReusableTokens", x)
    page = node("Contents", 30, tokens)
    pages.children[1] = page
end
function replacePage(x)
    page = node("Contents", x)
    pages.children[1] = page
end
updates, pageReads, markers, diagnostics = 0, 0, {}, {}
function getElement(name, e)
    if name == "Scene" then return scene end
    if name == "parent" and e == adapter then return hud end
end
function getChildren(e)
    if e == probe then searches = searches + 1 end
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


    @pytest.mark.parametrize("aspect,mode", [(16/9, "native"), (4/3, "cached")])
    def test_should_report_the_initial_menu_layout_once_only_when_enabled(aspect, mode):
        fast = load_scene("main", True, aspect)
        normal = load_scene("main", False, aspect)
        fast.advance(15)
        normal.advance(15)
        assert list(fast.diagnostics.values()) == [f"[n7-layout] mainmenu {mode}"]
        assert len(normal.diagnostics) == 0

    @pytest.mark.parametrize("screen", ["main", "book"])
    @pytest.mark.parametrize("initial", [1360/768, 4/3, 16/10, 21/9, 32/9])
    def test_should_follow_aspect_changes_and_reapply_the_offset_after_a_slide(screen, initial):
        fast = load_scene(screen, True, initial)
        normal = load_scene(screen, False, initial)
        for state in (fast, normal):
            initial_x = 30 + 1.2 * (360 * initial - 640)
            assert state.page["position.x"] == pytest.approx(initial_x, abs=0.0001)
            state.advance(10)
            state.page["position.x"] = 30
            state.advance(1)
            assert state.page["position.x"] == pytest.approx(initial_x, abs=0.0001)

        for aspect in (4/3, 21/9, 1360/768, 16/9, 16/10, 4/3):
            dx = 360 * aspect - 640
            for state in (fast, normal):
                state["__fitwin_A"] = aspect
                state.advance(1)
                assert state.page["position.x"] == pytest.approx(30 + 1.2 * dx)
                assert state.hud["position.x"] == pytest.approx(900 + dx)
            assert fast.page["position.x"] == normal.page["position.x"]

    @pytest.mark.parametrize("screen", ["main", "book"])
    def test_should_apply_live_tuning_without_accumulating_offsets(screen):
        for fast in (True, False):
            state = load_scene(screen, fast, 4/3)
            state.advance(4)
            tune = state["__fitwin_tune"]
            for factor in (0.5, 1.75, 0, 1.2):
                tune["page"] = factor
                state.advance(1)
                assert state.page["position.x"] == pytest.approx(30 - 160 * factor)
            tune["page"] = 0.75
            state["__fitwin_A"] = 21/9
            state.advance(1)
            assert state.page["position.x"] == pytest.approx(30 + 200 * 0.75)
            state["__fitwin_A"] = 16/9
            state.advance(1)
            assert state.page["position.x"] == pytest.approx(30)

    @pytest.mark.parametrize("screen", ["main", "book"])
    def test_should_leave_an_animated_page_alone_then_use_its_settled_position(screen):
        for fast in (True, False):
            state = load_scene(screen, fast, 4/3)
            for x in (72, 103, 145):
                state.page["position.x"] = x
                state.advance(1)
                assert state.page["position.x"] == x

            # Ten unchanged updates establish a new base. The following update
            # applies the live offset to that base instead of the original 30.
            state.advance(10)
            assert state.page["position.x"] == 145
            state.advance(1)
            assert state.page["position.x"] == pytest.approx(145 - 160 * 1.2)
            state.page["position.x"] = 145
            state.advance(1)
            assert state.page["position.x"] == pytest.approx(145 - 160 * 1.2)
            state["__fitwin_A"] = 16/9
            state.advance(1)
            assert state.page["position.x"] == pytest.approx(145)

    @pytest.mark.parametrize("aspect", [1360/768, 4/3, 16/10, 21/9, 32/9, 1.778])
    def test_should_avoid_repeated_tree_searches_and_track_dynamic_pages(aspect):
        fast = load_scene("main", True, aspect)
        normal = load_scene("main", False, aspect)
        before = fast.searches
        fast.advance(95)
        normal.advance(95)
        assert before > 0
        assert fast.searches == before
        assert normal.searches >= before + 95
        assert list(fast.markers.values()) == list(normal.markers.values())
        assert fast.updates == 95
        fast.replacePage(51)
        fast.advance(1)
        assert fast.page["position.x"] == pytest.approx(51 + 1.2 * (360 * aspect - 640), abs=0.001)
        fast.page["position.x"] = 51
        fast.advance(1)
        assert fast.page["position.x"] == pytest.approx(51 + 1.2 * (360 * aspect - 640), abs=0.001)
        fast.replacePages(60)
        fast["__fitwin_A"] = 2.5
        fast.advance(1)
        assert fast.page["position.x"] == pytest.approx(60 + 1.2 * (360 * 2.5 - 640))
    def test_should_update_replaced_layer_children_on_first_resize():
        fast = load_scene("main", True)
        fast.advance(5)
        fast.replacePages(51)
        fast.advance(5)
        fast["__fitwin_A"] = 21/9
        fast.advance(1)
        assert fast.page["position.x"] == pytest.approx(291)

    def test_should_find_new_map_tokens_after_a_page_change():
        fast = load_scene("book", True, 21/9)
        fast.advance(5)
        fast.addTokenPage(100)
        fast.advance(1)
        assert fast.tokens["position.x"] == pytest.approx(340)
        fast["__fitwin_A"] = 16/9
        fast.advance(1)
        assert fast.tokens["position.x"] == pytest.approx(100)
