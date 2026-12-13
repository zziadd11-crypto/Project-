#include "../client/win_network_client.hpp"
#include <atomic>
#include <memory>
#include <string>
#include <thread>

namespace {

constexpr int IDC_USER_EDIT = 101;
constexpr int IDC_IP_EDIT = 102;
constexpr int IDC_PORT_EDIT = 103;
constexpr int IDC_CONNECT_BTN = 104;
constexpr int IDC_DISCONNECT_BTN = 105;
constexpr int IDC_CLEAR_BTN = 106;
constexpr int IDC_STATUS_LBL = 107;
constexpr int IDC_HISTORY_EDIT = 108;
constexpr int IDC_MSG_EDIT = 109;
constexpr int IDC_SEND_BTN = 110;

constexpr UINT WM_APP_MSG = WM_APP + 1;
constexpr UINT WM_APP_STATUS = WM_APP + 2;
constexpr UINT WM_APP_ERROR = WM_APP + 3;

struct AppState {
    oschat::win_net::WinNetworkClient client;
    HWND hwnd{nullptr};
    HWND userEdit{nullptr};
    HWND ipEdit{nullptr};
    HWND portEdit{nullptr};
    HWND connectBtn{nullptr};
    HWND disconnectBtn{nullptr};
    HWND clearBtn{nullptr};
    HWND statusLbl{nullptr};
    HWND historyEdit{nullptr};
    HWND msgEdit{nullptr};
    HWND sendBtn{nullptr};
    HFONT uiFont{nullptr};

    std::atomic<bool> alive{true};
    std::atomic<bool> connecting{false};
    std::thread connectThread;
};

struct UiStatusPayload {
    bool connected;
    std::string text;
};

std::string getWindowTextStr(HWND h) {
    int len = ::GetWindowTextLengthA(h);
    std::string buf(static_cast<size_t>(len) + 1, '\0');
    ::GetWindowTextA(h, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(len));
    return buf;
}

void appendHistoryLine(AppState* st, const std::string& line) {
    std::string formatted = line + "\r\n";
    int textLen = ::GetWindowTextLengthA(st->historyEdit);
    ::SendMessageA(st->historyEdit, EM_SETSEL, static_cast<WPARAM>(textLen), static_cast<LPARAM>(textLen));
    ::SendMessageA(st->historyEdit, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(formatted.c_str()));
}

void updateControls(AppState* st, bool connected, bool connecting) {
    ::EnableWindow(st->userEdit, !connected && !connecting);
    ::EnableWindow(st->ipEdit, !connected && !connecting);
    ::EnableWindow(st->portEdit, !connected && !connecting);
    ::EnableWindow(st->connectBtn, !connected && !connecting);
    ::EnableWindow(st->disconnectBtn, connected);
    ::EnableWindow(st->msgEdit, connected);
    ::EnableWindow(st->sendBtn, connected);
}

void handleConnect(AppState* st) {
    if (st->connecting.load() || st->client.isConnected()) return;

    std::string user = getWindowTextStr(st->userEdit);
    std::string ip = getWindowTextStr(st->ipEdit);
    std::string portStr = getWindowTextStr(st->portEdit);

    std::string err;
    if (!oschat::win_net::isValidUsername(user, err)) {
        ::SetWindowTextA(st->statusLbl, err.c_str());
        appendHistoryLine(st, "[" + oschat::win_net::currentTimestamp() + "] Validation: " + err);
        return;
    }
    if (oschat::win_net::trim(ip).empty()) {
        err = "Server IP address cannot be empty.";
        ::SetWindowTextA(st->statusLbl, err.c_str());
        appendHistoryLine(st, "[" + oschat::win_net::currentTimestamp() + "] Validation: " + err);
        return;
    }
    uint16_t port = 0;
    if (!oschat::win_net::parsePort(portStr, port, err)) {
        ::SetWindowTextA(st->statusLbl, err.c_str());
        appendHistoryLine(st, "[" + oschat::win_net::currentTimestamp() + "] Validation: " + err);
        return;
    }

    if (st->connectThread.joinable()) st->connectThread.join();
    st->connecting.store(true);
    std::string msg = "Connecting to " + oschat::win_net::trim(ip) + ":" + std::to_string(port) + "...";
    ::SetWindowTextA(st->statusLbl, msg.c_str());
    updateControls(st, false, true);

    st->connectThread = std::thread([st, ip, port, user]() {
        std::string connErr;
        if (!st->client.connectToServer(ip, port, user, connErr)) {
            if (st->alive.load()) {
                auto* payload = new std::string(connErr);
                ::PostMessageA(st->hwnd, WM_APP_ERROR, 0, reinterpret_cast<LPARAM>(payload));
            }
        }
    });
}

void handleSend(AppState* st) {
    std::string text = getWindowTextStr(st->msgEdit);
    std::string err;
    if (!st->client.sendMessage(text, err)) {
        appendHistoryLine(st, "[" + oschat::win_net::currentTimestamp() + "] Warning: " + err);
        return;
    }
    ::SetWindowTextA(st->msgEdit, "");
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<AppState*>(::GetWindowLongPtrA(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTA*>(lParam);
            st = static_cast<AppState*>(cs->lpCreateParams);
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

            makeCtrl("STATIC", "Username", 0, 0, 16, 12, 160, 18, 0);
            makeCtrl("STATIC", "Server IP", 0, 0, 186, 12, 160, 18, 0);
            makeCtrl("STATIC", "Port", 0, 0, 356, 12, 70, 18, 0);

            st->userEdit = makeCtrl("EDIT", "Student1", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 16, 32, 160, 26, IDC_USER_EDIT);
            st->ipEdit = makeCtrl("EDIT", "127.0.0.1", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 186, 32, 160, 26, IDC_IP_EDIT);
            st->portEdit = makeCtrl("EDIT", "5555", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 356, 32, 70, 26, IDC_PORT_EDIT);

            st->connectBtn = makeCtrl("BUTTON", "Connect", BS_PUSHBUTTON | WS_TABSTOP, 0, 438, 31, 95, 28, IDC_CONNECT_BTN);
            st->disconnectBtn = makeCtrl("BUTTON", "Disconnect", BS_PUSHBUTTON | WS_TABSTOP, 0, 541, 31, 95, 28, IDC_DISCONNECT_BTN);
            st->clearBtn = makeCtrl("BUTTON", "Clear Chat", BS_PUSHBUTTON | WS_TABSTOP, 0, 644, 31, 90, 28, IDC_CLEAR_BTN);

            st->statusLbl = makeCtrl("STATIC", "Status: Disconnected - Enter Server IP & Port, then click Connect.",
                                     0, 0, 16, 68, 718, 20, IDC_STATUS_LBL);

            st->historyEdit = makeCtrl("EDIT", "",
                                       ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
                                       WS_EX_CLIENTEDGE, 16, 94, 718, 340, IDC_HISTORY_EDIT);

            st->msgEdit = makeCtrl("EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                                   16, 446, 616, 28, IDC_MSG_EDIT);
            st->sendBtn = makeCtrl("BUTTON", "Send", BS_DEFPUSHBUTTON | WS_TABSTOP, 0,
                                   642, 445, 92, 30, IDC_SEND_BTN);

            updateControls(st, false, false);

            st->client.setMessageCallback([st](const oschat::win_net::ChatPacket& pkt) {
                if (!st->alive.load()) return;
                auto* copy = new oschat::win_net::ChatPacket(pkt);
                ::PostMessageA(st->hwnd, WM_APP_MSG, 0, reinterpret_cast<LPARAM>(copy));
            });
            st->client.setStatusCallback([st](bool connected, const std::string& statusText) {
                if (!st->alive.load()) return;
                auto* payload = new UiStatusPayload{connected, statusText};
                ::PostMessageA(st->hwnd, WM_APP_STATUS, 0, reinterpret_cast<LPARAM>(payload));
            });
            st->client.setErrorCallback([st](const std::string& errText) {
                if (!st->alive.load()) return;
                auto* payload = new std::string(errText);
                ::PostMessageA(st->hwnd, WM_APP_ERROR, 0, reinterpret_cast<LPARAM>(payload));
            });
            return 0;
        }
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            if (id == IDC_CONNECT_BTN) handleConnect(st);
            else if (id == IDC_DISCONNECT_BTN) st->client.disconnect();
            else if (id == IDC_CLEAR_BTN) ::SetWindowTextA(st->historyEdit, "");
            else if (id == IDC_SEND_BTN) handleSend(st);
            return 0;
        }
        case WM_APP_MSG: {
            std::unique_ptr<oschat::win_net::ChatPacket> pkt(reinterpret_cast<oschat::win_net::ChatPacket*>(lParam));
            if (st && pkt) {
                if (pkt->type == oschat::win_net::PacketType::SYSTEM) {
                    appendHistoryLine(st, "[" + pkt->timestamp + "] * " + pkt->body);
                } else {
                    appendHistoryLine(st, "[" + pkt->timestamp + "] " + pkt->sender + ": " + pkt->body);
                }
            }
            return 0;
        }
        case WM_APP_STATUS: {
            std::unique_ptr<UiStatusPayload> payload(reinterpret_cast<UiStatusPayload*>(lParam));
            if (st && payload) {
                st->connecting.store(false);
                ::SetWindowTextA(st->statusLbl, ("Status: " + payload->text).c_str());
                updateControls(st, payload->connected, false);
                if (payload->connected) ::SetFocus(st->msgEdit);
            }
            return 0;
        }
        case WM_APP_ERROR: {
            std::unique_ptr<std::string> err(reinterpret_cast<std::string*>(lParam));
            if (st && err) {
                st->connecting.store(false);
                ::SetWindowTextA(st->statusLbl, ("Error: " + *err).c_str());
                updateControls(st, st->client.isConnected(), false);
                appendHistoryLine(st, "[" + oschat::win_net::currentTimestamp() + "] Error: " + *err);
            }
            return 0;
        }
        case WM_CLOSE:
            if (st) {
                st->alive.store(false);
                st->client.disconnect();
                if (st->connectThread.joinable()) st->connectThread.join();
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
    oschat::win_net::WsaSession wsa;
    if (!wsa.ok()) {
        ::MessageBoxA(nullptr, "WSAStartup failed.", "Winsock Error", MB_ICONERROR);
        return 1;
    }

    WNDCLASSA wc{};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hCursor = ::LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "OSChatWinNetworkClass";
    ::RegisterClassA(&wc);

    AppState state;
    HWND hwnd = ::CreateWindowExA(
        0,
        wc.lpszClassName,
        "OS Project - Network Chat (Windows Winsock2 & Multithreading)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 766, 530,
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
