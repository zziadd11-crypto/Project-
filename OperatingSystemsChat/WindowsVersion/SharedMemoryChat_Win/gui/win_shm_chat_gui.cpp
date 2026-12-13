#include "../ipc/win_shm_chat_manager.hpp"
#include <atomic>
#include <memory>
#include <string>

namespace {

constexpr int IDC_USER_EDIT = 201;
constexpr int IDC_MAP_EDIT = 202;
constexpr int IDC_JOIN_BTN = 203;
constexpr int IDC_LEAVE_BTN = 204;
constexpr int IDC_CLEAR_BTN = 205;
constexpr int IDC_STATUS_LBL = 206;
constexpr int IDC_HISTORY_EDIT = 207;
constexpr int IDC_MSG_EDIT = 208;
constexpr int IDC_SEND_BTN = 209;

constexpr UINT WM_APP_SHM_MSG = WM_APP + 11;
constexpr UINT WM_APP_SHM_STATUS = WM_APP + 12;

struct ShmAppState {
    oschat::win_shm::WinShmChatManager manager;
    HWND hwnd{nullptr};
    HWND userEdit{nullptr};
    HWND mapEdit{nullptr};
    HWND joinBtn{nullptr};
    HWND leaveBtn{nullptr};
    HWND clearBtn{nullptr};
    HWND statusLbl{nullptr};
    HWND historyEdit{nullptr};
    HWND msgEdit{nullptr};
    HWND sendBtn{nullptr};
    HFONT uiFont{nullptr};
    std::atomic<bool> alive{true};
};

struct UiShmStatus {
    bool joined;
    std::string text;
};

std::string getWindowTextStr(HWND h) {
    int len = ::GetWindowTextLengthA(h);
    std::string buf(static_cast<size_t>(len) + 1, '\0');
    ::GetWindowTextA(h, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(len));
    return buf;
}

void appendHistoryLine(ShmAppState* st, const std::string& line) {
    std::string formatted = line + "\r\n";
    int textLen = ::GetWindowTextLengthA(st->historyEdit);
    ::SendMessageA(st->historyEdit, EM_SETSEL, static_cast<WPARAM>(textLen), static_cast<LPARAM>(textLen));
    ::SendMessageA(st->historyEdit, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(formatted.c_str()));
}

void updateControls(ShmAppState* st, bool joined) {
    ::EnableWindow(st->userEdit, !joined);
    ::EnableWindow(st->mapEdit, !joined);
    ::EnableWindow(st->joinBtn, !joined);
    ::EnableWindow(st->leaveBtn, joined);
    ::EnableWindow(st->msgEdit, joined);
    ::EnableWindow(st->sendBtn, joined);
}

void handleJoin(ShmAppState* st) {
    std::string user = getWindowTextStr(st->userEdit);
    std::string mapName = getWindowTextStr(st->mapEdit);
    std::string err;
    if (!st->manager.join(mapName, user, err)) {
        ::SetWindowTextA(st->statusLbl, ("Error: " + err).c_str());
        appendHistoryLine(st, "[" + oschat::win_shm::currentTimestamp() + "] Error: " + err);
    }
}

void handleSend(ShmAppState* st) {
    std::string text = getWindowTextStr(st->msgEdit);
    std::string err;
    if (!st->manager.sendMessage(text, err)) {
        appendHistoryLine(st, "[" + oschat::win_shm::currentTimestamp() + "] Warning: " + err);
        return;
    }
    ::SetWindowTextA(st->msgEdit, "");
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ShmAppState*>(::GetWindowLongPtrA(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTA*>(lParam);
            st = static_cast<ShmAppState*>(cs->lpCreateParams);
            st->hwnd = hwnd;
            ::SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

            st->uiFont = ::CreateFontA(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");

            auto makeCtrl = [&](const char* cls, const char* txt, DWORD style, DWORD exStyle,
                                int x, int y, int w, int h, int id) {
                HWND ctrl = ::CreateWindowExA(exStyle, cls, txt, WS_CHILD | WS_VISIBLE | style,
                                              x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                              cs->hInstance, nullptr);
                ::SendMessageA(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(st->uiFont), TRUE);
                return ctrl;
            };

            makeCtrl("STATIC", "Username", 0, 0, 16, 12, 180, 18, 0);
            makeCtrl("STATIC", "Shared Memory Mapping Name", 0, 0, 206, 12, 220, 18, 0);

            std::string defUser = "Process-" + std::to_string(::GetCurrentProcessId());
            st->userEdit = makeCtrl("EDIT", defUser.c_str(), ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                                    16, 32, 180, 26, IDC_USER_EDIT);
            st->mapEdit = makeCtrl("EDIT", oschat::win_shm::DEFAULT_SHM_NAME, ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                                   206, 32, 200, 26, IDC_MAP_EDIT);

            st->joinBtn = makeCtrl("BUTTON", "Join / Connect", BS_PUSHBUTTON | WS_TABSTOP, 0,
                                   416, 31, 110, 28, IDC_JOIN_BTN);
            st->leaveBtn = makeCtrl("BUTTON", "Disconnect", BS_PUSHBUTTON | WS_TABSTOP, 0,
                                    534, 31, 95, 28, IDC_LEAVE_BTN);
            st->clearBtn = makeCtrl("BUTTON", "Clear Chat", BS_PUSHBUTTON | WS_TABSTOP, 0,
                                    637, 31, 90, 28, IDC_CLEAR_BTN);

            st->statusLbl = makeCtrl("STATIC", "Status: Detached - Enter Username and click Join / Connect.",
                                     0, 0, 16, 68, 712, 20, IDC_STATUS_LBL);

            st->historyEdit = makeCtrl("EDIT", "",
                                       ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
                                       WS_EX_CLIENTEDGE, 16, 94, 712, 340, IDC_HISTORY_EDIT);

            st->msgEdit = makeCtrl("EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                                   16, 446, 610, 28, IDC_MSG_EDIT);
            st->sendBtn = makeCtrl("BUTTON", "Send", BS_DEFPUSHBUTTON | WS_TABSTOP, 0,
                                   636, 445, 92, 30, IDC_SEND_BTN);

            updateControls(st, false);

            st->manager.setMessageCallback([st](const oschat::win_shm::ChatEvent& ev) {
                if (!st->alive.load()) return;
                auto* copy = new oschat::win_shm::ChatEvent(ev);
                ::PostMessageA(st->hwnd, WM_APP_SHM_MSG, 0, reinterpret_cast<LPARAM>(copy));
            });
            st->manager.setStatusCallback([st](bool joined, const std::string& text) {
                if (!st->alive.load()) return;
                auto* payload = new UiShmStatus{joined, text};
                ::PostMessageA(st->hwnd, WM_APP_SHM_STATUS, 0, reinterpret_cast<LPARAM>(payload));
            });
            return 0;
        }
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            if (id == IDC_JOIN_BTN) handleJoin(st);
            else if (id == IDC_LEAVE_BTN) st->manager.leave();
            else if (id == IDC_CLEAR_BTN) ::SetWindowTextA(st->historyEdit, "");
            else if (id == IDC_SEND_BTN) handleSend(st);
            return 0;
        }
        case WM_APP_SHM_MSG: {
            std::unique_ptr<oschat::win_shm::ChatEvent> ev(reinterpret_cast<oschat::win_shm::ChatEvent*>(lParam));
            if (st && ev) {
                if (ev->isSystem) {
                    appendHistoryLine(st, "[" + ev->timestamp + "] * " + ev->text);
                } else {
                    appendHistoryLine(st, "[" + ev->timestamp + "] " + ev->sender +
                                              " (PID " + std::to_string(ev->senderPid) + "): " + ev->text);
                }
            }
            return 0;
        }
        case WM_APP_SHM_STATUS: {
            std::unique_ptr<UiShmStatus> payload(reinterpret_cast<UiShmStatus*>(lParam));
            if (st && payload) {
                ::SetWindowTextA(st->statusLbl, ("Status: " + payload->text).c_str());
                updateControls(st, payload->joined);
                if (payload->joined) ::SetFocus(st->msgEdit);
            }
            return 0;
        }
        case WM_CLOSE:
            if (st) {
                st->alive.store(false);
                st->manager.leave();
                if (st->uiFont) ::DeleteObject(st->uiFont);
            }
            ::DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            ::PostQuitMessage(0);
            return 0;
    }
    return ::DefWindowProcA(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hCursor = ::LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "OSChatWinShmClass";
    ::RegisterClassA(&wc);

    ShmAppState state;
    HWND hwnd = ::CreateWindowExA(
        0,
        wc.lpszClassName,
        "OS Project - Shared Memory Chat (Windows FileMapping & Semaphores)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 760, 530,
        nullptr, nullptr, hInstance, &state);

    ::ShowWindow(hwnd, nCmdShow);
    ::UpdateWindow(hwnd);

    MSG msg{};
    while (::GetMessageA(&msg, nullptr, 0, 0) > 0) {
        if (!::IsDialogMessageA(hwnd, &msg)) {
            ::TranslateMessage(&msg);
            ::DispatchMessageA(&msg);
        }
    }
    return 0;
}
