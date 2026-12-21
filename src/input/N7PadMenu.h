// Local co-op controls. A game-window key event distinguishes the physical End
// key from keypad 1 even when Num Lock is off. No global input interception.
#pragma once

#include "N7PadRouting.h"

#ifdef _WIN32
#include <windows.h>
#include <process.h>
#include <cstddef>
#include <limits>
#include <rex/ui/ui_event.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>

namespace fable2::padmenu {
namespace panel {

inline constexpr const wchar_t* kOptions[] = {
    L"Keyboard", L"Controller 1", L"Controller 2",
    L"Controller 1 + Keyboard", L"Controller 2 + Keyboard"};

inline constexpr const wchar_t* Hint(int a, int b) {
  if (!Valid(a, b)) {
    return L"That controller is already in use.\r\nChoose a different controller or the keyboard.";
  }
  if (Keyboard(a) && Keyboard(b)) {
    return L"Player 1 uses WASD and the mouse.\r\nPlayer 2 uses the numeric keypad.";
  }
  if (Keyboard(a)) return L"Player 1 uses WASD and the mouse.";
  if (Keyboard(b)) return L"Player 2 uses WASD and the mouse.";
  return L"Each player uses a separate controller.";
}

inline constexpr bool Press(rex::ui::VirtualKey key, bool repeat) {
  return key == rex::ui::VirtualKey::kEnd && !repeat;
}

inline constexpr bool CloseKey(WPARAM key, LPARAM flags) {
  // Bit 30 indicates auto-repeat. VK_END without bit 24 is keypad 1.
  return !(flags & (1u << 30)) &&
         (key == VK_ESCAPE || (key == VK_END && (flags & (1u << 24))));
}

inline std::atomic<HWND> pending{nullptr};
inline std::atomic<bool> running{false}, dismiss{false};

class Listener final : public rex::ui::WindowInputListener {
 public:
  void OnKeyDown(rex::ui::KeyEvent& event) override {
    if (!Press(event.virtual_key(), event.prev_state()) || !event.target()) return;
    auto window = static_cast<HWND>(event.target()->GetNativeWindowHandle());
    if (!window) return;
    HWND root = GetAncestor(window, GA_ROOT);
    if (root && root == GetForegroundWindow()) pending.store(root, std::memory_order_release);
  }
};

enum : int { kTitle = 11, kDescription, kOne, kTwo, kPadOne, kPadTwo, kStatus, kKeys };
inline constexpr COLORREF kPaper = RGB(246, 245, 239), kInk = RGB(28, 48, 56);
inline constexpr COLORREF kTeal = RGB(19, 88, 88), kError = RGB(151, 41, 28);

struct Dialog {
  HWND owner, hwnd{};
  HFONT body{}, title{}, bold{};
  HBRUSH paper = CreateSolidBrush(kPaper), banner = CreateSolidBrush(kInk);
  int dpi = 96;
  bool error{};
  ~Dialog() {
    if (body) DeleteObject(body);
    if (title) DeleteObject(title);
    if (bold) DeleteObject(bold);
    if (paper) DeleteObject(paper);
    if (banner) DeleteObject(banner);
  }

  int px(int value) const { return MulDiv(value, dpi, 96); }
  HFONT font(int size, int weight) const {
    return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  }
  int choice(int id) const {
    return static_cast<int>(SendDlgItemMessageW(hwnd, id, CB_GETCURSEL, 0, 0));
  }
  void update(bool failed = false) {
    const int a = choice(kPadOne), b = choice(kPadTwo);
    error = failed || !Valid(a, b);
    SetDlgItemTextW(hwnd, kStatus, failed
        ? L"Could not save your settings.\r\nYour previous controls are still active." : Hint(a, b));
    EnableWindow(GetDlgItem(hwnd, IDOK), Valid(a, b));
    InvalidateRect(GetDlgItem(hwnd, kStatus), nullptr, TRUE);
  }
  bool init() {
    dpi = static_cast<int>(GetDpiForWindow(owner));
    if (dpi < 96) dpi = 96;
    body = font(15, FW_NORMAL);
    title = font(24, FW_SEMIBOLD);
    bold = font(15, FW_SEMIBOLD);
    if (!paper || !banner || !body || !title || !bold) return false;

    RECT bounds{0, 0, px(468), px(321)}, game{};
    if (!GetWindowRect(owner, &game)) return false;
    AdjustWindowRectExForDpi(&bounds, static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE)),
                             FALSE, static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE)), dpi);
    const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    int x = (game.left + game.right - width) / 2, y = (game.top + game.bottom - height) / 2;
    MONITORINFO mi{sizeof(MONITORINFO)};
    if (GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi)) {
      if (x + width > mi.rcWork.right) x = mi.rcWork.right - width;
      if (y + height > mi.rcWork.bottom) y = mi.rcWork.bottom - height;
      if (x < mi.rcWork.left) x = mi.rcWork.left;
      if (y < mi.rcWork.top) y = mi.rcWork.top;
    }
    SetWindowPos(hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    auto add = [&](int id, LPCWSTR cls, LPCWSTR text, DWORD style, int l, int t,
                   int w, int h, HFONT f) -> HWND {
      HWND child = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, px(l), px(t),
                                   px(w), px(h), hwnd, reinterpret_cast<HMENU>(INT_PTR(id)),
                                   GetModuleHandleW(nullptr), nullptr);
      if (child) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(f), FALSE);
      return child;
    };
    if (!add(kTitle, L"STATIC", L"Local co-op", 0, 24, 10, 420, 33, title) ||
        !add(kDescription, L"STATIC", L"Choose how each player controls their hero.",
             0, 25, 45, 416, 23, body)) return false;
    const auto choices = Choices();
    for (int user = 0; user < 2; ++user) {
      const int top = 96 + user * 46;
      if (!add(kOne + user, L"STATIC", user ? L"Player &2" : L"Player &1",
               SS_CENTERIMAGE, 25, top, 105, 26, bold)) return false;
      HWND box = add(kPadOne + user, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL |
                     CBS_DROPDOWNLIST | CBS_HASSTRINGS, 138, top, 305, 184, body);
      if (!box) return false;
      for (auto item : kOptions) {
        if (SendMessageW(box, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item)) < 0) return false;
      }
      if (SendMessageW(box, CB_SETCURSEL, At(choices, user), 0) == CB_ERR) return false;
    }
    if (!add(kStatus, L"STATIC", L"", 0, 25, 187, 418, 46, body) ||
        !add(kKeys, L"STATIC", L"Press End to open this menu. Press End or Esc to close it.",
             0, 25, 234, 419, 23, body) ||
        !add(IDCANCEL, L"BUTTON", L"Cancel", WS_TABSTOP | BS_OWNERDRAW,
             170, 269, 124, 34, bold) ||
        !add(IDOK, L"BUTTON", L"Apply", WS_TABSTOP | BS_OWNERDRAW,
             305, 269, 138, 34, bold)) return false;
    update();
    SetFocus(GetDlgItem(hwnd, kPadOne));
    return SetTimer(hwnd, 1, 150, nullptr) != 0;
  }

  void draw(const DRAWITEMSTRUCT& d) const {
    const bool primary = d.CtlID == IDOK, down = d.itemState & ODS_SELECTED;
    const bool disabled = d.itemState & ODS_DISABLED;
    const COLORREF bg = disabled ? RGB(218, 222, 222)
        : primary ? (down ? kInk : kTeal) : (down ? RGB(194, 208, 206) : RGB(222, 231, 227));
    auto dc = d.hDC;
    int saved = SaveDC(dc);
    SetDCBrushColor(dc, bg);
    RECT r = d.rcItem;
    FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? RGB(88, 96, 99) : primary ? RGB(255,255,255) : kInk);
    SelectObject(dc, bold);
    wchar_t text[48]{};
    GetWindowTextW(d.hwndItem, text, 48);
    DrawTextW(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (d.itemState & ODS_FOCUS) {
      InflateRect(&r, -px(3), -px(3));
      DrawFocusRect(dc, &r);
    }
    RestoreDC(dc, saved);
  }

  static INT_PTR CALLBACK procedure(HWND wnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INITDIALOG) {
      auto* state = reinterpret_cast<Dialog*>(l);
      SetWindowLongPtrW(wnd, DWLP_USER, l);
      state->hwnd = wnd;
      if (!state->init()) DestroyWindow(wnd);
      return FALSE;
    }
    auto* state = reinterpret_cast<Dialog*>(GetWindowLongPtrW(wnd, DWLP_USER));
    if (!state) return FALSE;
    switch (msg) {
      case WM_ERASEBKGND: {
        RECT r{};
        GetClientRect(wnd, &r);
        const auto dc = reinterpret_cast<HDC>(w);
        FillRect(dc, &r, state->paper);
        r.bottom = state->px(77);
        FillRect(dc, &r, state->banner);
        return TRUE;
      }
      case WM_CTLCOLORSTATIC: {
        const auto dc = reinterpret_cast<HDC>(w);
        const int id = GetDlgCtrlID(reinterpret_cast<HWND>(l));
        const bool header = id == kTitle || id == kDescription;
        SetBkColor(dc, header ? kInk : kPaper);
        SetTextColor(dc, id == kTitle ? RGB(255,252,238) :
                         id == kDescription ? RGB(221,213,167) :
                         id == kStatus ? (state->error ? kError : kTeal) :
                         id == kKeys ? RGB(86,102,107) : kInk);
        return reinterpret_cast<INT_PTR>(header ? state->banner : state->paper);
      }
      case WM_DRAWITEM:
        state->draw(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));
        return TRUE;
      case WM_COMMAND: {
        const int id = LOWORD(w);
        if ((id == kPadOne || id == kPadTwo) && HIWORD(w) == CBN_SELCHANGE) {
          state->update();
        } else if (id == IDCANCEL) {
          DestroyWindow(wnd);
        } else if (id == IDOK) {
          const int a = state->choice(kPadOne), b = state->choice(kPadTwo);
          if (!Valid(a,b)) state->update();
          else if (Apply(a,b)) DestroyWindow(wnd);
          else state->update(true);
        } else return FALSE;
        return TRUE;
      }
      case WM_TIMER:
        if (dismiss.load(std::memory_order_acquire) || !IsWindow(state->owner)) DestroyWindow(wnd);
        return TRUE;
      case WM_CLOSE:
        DestroyWindow(wnd);
        return TRUE;
      case WM_DESTROY:
        PostQuitMessage(0);
        return TRUE;
    }
    return FALSE;
  }
};

// The owning game window remains enabled. No waits, disk IO, message dispatch
// or synchronous cross-thread SendMessage on the input polling path.
inline unsigned __stdcall Run(void* arg) {
  const HWND owner = static_cast<HWND>(arg);
  if (owner == GetForegroundWindow()) {
    Dialog state{owner};
    struct alignas(DWORD) Template {
      DLGTEMPLATE header;
      WORD menu, window_class, title;
    };
    static_assert(offsetof(Template, menu) == sizeof(DLGTEMPLATE));
    Template desc{};
    desc.header.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    desc.header.cx = 300;
    desc.header.cy = 200;
    HWND wnd = CreateDialogIndirectParamW(GetModuleHandleW(nullptr), &desc.header, owner,
                                          Dialog::procedure, reinterpret_cast<LPARAM>(&state));
    if (wnd && IsWindow(wnd)) {
      SetWindowTextW(wnd, L"Fable II  \u00b7  Local co-op");
      ShowWindow(wnd, SW_SHOWNORMAL);
      SetForegroundWindow(wnd);
      SetFocus(GetDlgItem(wnd, kPadOne));
      MSG message{};
      while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (message.message == WM_KEYDOWN) {
          if (CloseKey(message.wParam, message.lParam)) {
            DestroyWindow(wnd);
            continue;
          }
          if (message.wParam == VK_END || message.wParam == VK_ESCAPE) continue;
        }
        if (!IsDialogMessageW(wnd, &message)) {
          TranslateMessage(&message);
          DispatchMessageW(&message);
        }
      }
      if (IsWindow(wnd)) DestroyWindow(wnd);
    }
  }
  dismiss.store(false, std::memory_order_release);
  running.store(false, std::memory_order_release);
  return 0;
}

}  // namespace panel

inline void Install(rex::ui::Window* window) {
  if (!window) return;
  static panel::Listener listener;
  window->AddInputListener(&listener, (std::numeric_limits<size_t>::max)() / 2);
}

inline void Poll(bool game_focused, bool end_down) {
  using namespace panel;
  // GetAsyncKeyState(VK_END) alone also fires for keypad 1. Require the
  // physical game-window key event, preserving a short tap between polls.
  if (!end_down && !pending.load(std::memory_order_acquire)) return;
  HWND owner = pending.exchange(nullptr, std::memory_order_acq_rel);
  if (!owner || !game_focused || owner != GetForegroundWindow()) return;
  if (running.exchange(true, std::memory_order_acq_rel)) {
    dismiss.store(true, std::memory_order_release);
    return;
  }
  const uintptr_t handle = _beginthreadex(nullptr, 0, panel::Run, owner, 0, nullptr);
  if (handle) CloseHandle(reinterpret_cast<HANDLE>(handle));
  else running.store(false, std::memory_order_release);
}
}  // namespace fable2::padmenu
#endif
