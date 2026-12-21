// Keep the game window active even in exclusive fullscreen. End is delivered
// by the game window, so Num Pad 1 with Num Lock off cannot open the panel.
#pragma once

#include "N7PanelState.h"

#ifdef _WIN32
#include <algorithm>
#include <limits>
#include <imgui.h>
#include <rex/logging/macros.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>

namespace fable2::padmenu {
namespace panel {
class Listener final : public rex::ui::WindowInputListener {
 public:
  void OnKeyDown(rex::ui::KeyEvent& event) override {
    using Key = rex::ui::VirtualKey;
    if (event.prev_state() || !event.target()) return;
    const auto key = event.virtual_key();
    if (key != Key::kEnd && !Capturing()) return;
    auto hwnd = static_cast<HWND>(event.target()->GetNativeWindowHandle());
    if (!hwnd || GetAncestor(hwnd, GA_ROOT) != GetForegroundWindow()) return;
    switch (key) {
      case Key::kEnd: Post(kToggle); break;
      case Key::kEscape: Post(kCancel); break;
      case Key::kReturn: Post(kApply); break;
      case Key::kUp: case Key::kDown: case Key::kTab: Post(kRow); break;
      case Key::kLeft: Post(kPrev); break;
      case Key::kRight: Post(kNext); break;
      default: return;
    }
    event.set_handled(true);
  }
};
}  // namespace panel

inline void Install(rex::ui::Window* window) {
  if (!window) return;
  static panel::Listener listener;
  window->AddInputListener(&listener, (std::numeric_limits<size_t>::max)() / 2);
}

// The drawer owns the frame, the app owns the dialog, and only this UI
// thread edits the pending choices. Never open a second native window.
class PadDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit PadDialog(rex::ui::ImGuiDrawer* drawer) : rex::ui::ImGuiDialog(drawer) {}

 private:
  int pick_[2]{}, row_ = 0;
  bool open_ = false, failed_ = false;

  void Finish(bool saved) {
    open_ = false;
    ReleasePanel();
    REXLOG_INFO("[n7-pads] overlay closed saved={} p1={} p2={}", saved, GetChoice(0), GetChoice(1));
  }

  void OnDraw(ImGuiIO& io) override {
    const unsigned action = actions.exchange(0, std::memory_order_acq_rel);
    if (!open_) {
      if (!(action & kToggle)) return;
      const auto pair = Choices();
      pick_[0] = At(pair, 0);
      pick_[1] = At(pair, 1);
      row_ = 0;
      failed_ = false;
      open_ = true;
      BeginPanel();
      REXLOG_INFO("[n7-pads] overlay opened p1={} p2={}", pick_[0], pick_[1]);
    } else if (action & (kToggle | kCancel)) {
      Finish(false);
      return;
    }
    if (action & kRow) row_ ^= 1;
    if (action & (kPrev | kNext)) {
      pick_[row_] = Cycle(pick_[row_], (action & kPrev) ? -1 : 1);
      failed_ = false;
    }

    bool save = (action & kApply) != 0, cancel = false;
    const float w = (std::min)(460.0f, io.DisplaySize.x - 12.0f);
    const float h = (std::min)(264.0f, io.DisplaySize.y - 12.0f);
    if (w < 100.0f || h < 70.0f) return;
    ImGui::SetNextWindowPos({io.DisplaySize.x * .5f, io.DisplaySize.y * .5f},
                            ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSize({w, h});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.055f, .105f, .125f, .99f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.98f, .94f, .83f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.14f, .24f, .27f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.21f, .40f, .42f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(.28f, .48f, .49f, 1.f));
    if (ImGui::Begin("##N7Controls", nullptr, ImGuiWindowFlags_NoDecoration |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoNav)) {
      ImGui::TextWrapped("LOCAL CO-OP    /    Input devices");
      ImGui::Separator();
      ImGui::TextWrapped("Select a player and change the device with the arrow keys.");
      for (int i = 0; i < 2; ++i) {
        const bool selected = row_ == i;
        if (selected) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.44f, .32f, .13f, 1.f));
        if (ImGui::Button(i ? "Player 2" : "Player 1", {84, 34})) row_ = i;
        if (selected) ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::PushItemWidth((std::max)(110.0f, w - 126.f));
        if (ImGui::Combo(i ? "##device2" : "##device1", &pick_[i],
                         "Keyboard\0Controller 1\0Controller 2\0Controller 1 + Keyboard\0Controller 2 + Keyboard\0")) {
          row_ = i;
          failed_ = false;
        }
        ImGui::PopItemWidth();
      }
      const bool valid = Valid(pick_[0], pick_[1]);
      ImGui::TextWrapped("%s", failed_ ? "Could not save. Previous controls are still active." :
          !valid ? "A controller can only be assigned to one player." :
          Keyboard(pick_[0]) && Keyboard(pick_[1]) ? "Player 1 uses WASD. Player 2 uses the numeric keypad." :
          "Button prompts follow the device used by Player 1.");
      ImGui::Separator();
      if (ImGui::Button("Cancel", {112, 32})) cancel = true;
      ImGui::SameLine();
      if (valid && ImGui::Button("Apply", {112, 32})) save = true;
      ImGui::TextWrapped("Enter   Apply      Esc   Cancel      F6   Join in game");
    }
    ImGui::End();
    ImGui::PopStyleColor(5);
    if (cancel) Finish(false);
    else if (save && Valid(pick_[0], pick_[1])) {
      if (Apply(pick_[0], pick_[1])) Finish(true);
      else failed_ = true;
    }
  }
};
}  // namespace fable2::padmenu
#endif
