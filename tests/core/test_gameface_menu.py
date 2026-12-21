"""Check the menu hooks with the same C++ parser as the world-thread tests.

The queue flag only avoids a drain attempt. It must not swallow a pending
broadcast, a retry, an automatic script, or an event for the console.
"""
import re

from .test_world_thread_runscript import named, source_tree

GUI = "src/core/fable2_gui_lua.h"
LAYOUT = "src/core/fable2_fit_window_ui.h"


def body(name, path=GUI):
    function, = named(name, path)
    return function.body


def describe_gameface_queue():
    def test_should_publish_every_enqueue_including_retries_and_broadcasts():
        found = set()
        for func in source_tree()[0]:
            if func.path != GUI:
                continue
            for push in re.finditer(r"s\.pending\.push_(front|back)\([^;]+;", func.body):
                found.add((func.name, push[1]))
                assert re.match(r"\s*s\.has_work\.store\(true,\s*std::memory_order_release\)",
                                func.body[push.end():]), func.name
        assert found == {("drain", "front"), ("drain", "back"),
                         ("enqueue", "back"), ("enqueue_all", "back")}

    def test_should_keep_the_flag_set_when_other_commands_remain():
        assert re.search(r"s\.pending\.pop_front\(\);\s*"
                         r"s\.has_work\.store\(!s\.pending\.empty\(\),\s*std::memory_order_release\)",
                         body("drain"))

    def test_should_only_gate_the_drain_in_the_three_native_hooks():
        hooks = [f for f in source_tree()[0] if f.path == GUI and "guilua::run_auto(" in f.body]
        assert len(hooks) == 3
        for hook in hooks:
            code = hook.body
            assert code.index("run_auto(") < code.index("note_state(") < code.index("has_work.")
            assert re.search(r"if\s*\(s\.has_work\.load\(std::memory_order_acquire\)\)\s*"
                             r"fable2::guilua::drain\(ctx,\s*base\);", code)
            assert code.index("drain(") < code.index("__imp__" + hook.name + "(")
            assert "s.pending" not in code


def describe_gameface_messages():
    def test_should_forward_events_and_mark_menu_video_before_the_logging_gate():
        code = body("OnGamefaceMessage", LAYOUT)
        gate = code.index("LogLayout(")
        assert code.index("uievents::OnMessage(") < gate
        assert code.index("g_menu_ms.store(") < gate

    def test_should_preserve_forced_logging_unless_fast_layout_is_enabled():
        assert re.search(r"return\s+!FastLayout\(\)\s*\|\|\s*REXCVAR_GET\(fit_window_ui_log\)",
                         body("LogLayout", LAYOUT))
        assert "FastLayout()" in body("BuildScript", LAYOUT)
