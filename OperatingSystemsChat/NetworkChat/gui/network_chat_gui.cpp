#include "../client/network_client.hpp"
#include <atomic>
#include <csignal>
#include <gtk/gtk.h>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace {

struct GuiState {
    oschat::net::NetworkClient client;
    GtkWidget* window{nullptr};
    GtkWidget* usernameEntry{nullptr};
    GtkWidget* ipEntry{nullptr};
    GtkWidget* portEntry{nullptr};
    GtkWidget* connectBtn{nullptr};
    GtkWidget* disconnectBtn{nullptr};
    GtkWidget* statusLabel{nullptr};
    GtkWidget* statusDot{nullptr};
    GtkWidget* chatView{nullptr};
    GtkTextBuffer* chatBuffer{nullptr};
    GtkWidget* messageEntry{nullptr};
    GtkWidget* sendBtn{nullptr};
    GtkWidget* clearBtn{nullptr};

    std::atomic<bool> alive{true};
    std::atomic<bool> connecting{false};
    std::thread connectThread;
    int statusState{0}; // 0=offline, 1=connecting, 2=online
};

gboolean onDrawStatusDot(GtkWidget* widget, cairo_t* cr, gpointer userData) {
    auto* st = static_cast<GuiState*>(userData);
    GtkAllocation alloc;
    gtk_widget_get_allocation(widget, &alloc);
    double cx = alloc.width / 2.0;
    double cy = alloc.height / 2.0;
    double r = std::min(cx, cy) - 1.0;

    if (st->statusState == 2) {
        cairo_set_source_rgb(cr, 0.086, 0.639, 0.290); // #16a34a
    } else if (st->statusState == 1) {
        cairo_set_source_rgb(cr, 0.851, 0.467, 0.024); // #d97706
    } else {
        cairo_set_source_rgb(cr, 0.863, 0.149, 0.149); // #dc2626
    }
    cairo_arc(cr, cx, cy, r, 0, 2 * G_PI);
    cairo_fill(cr);
    return FALSE;
}

struct UiPacketEvent {
    GuiState* state;
    oschat::net::ChatPacket pkt;
};

struct UiStatusEvent {
    GuiState* state;
    bool connected;
    std::string text;
};

struct UiErrorEvent {
    GuiState* state;
    std::string error;
};

void scrollToBottom(GuiState* st) {
    GtkTextIter endIter;
    gtk_text_buffer_get_end_iter(st->chatBuffer, &endIter);
    GtkTextMark* mark = gtk_text_buffer_get_insert(st->chatBuffer);
    gtk_text_buffer_place_cursor(st->chatBuffer, &endIter);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(st->chatView), mark);
}

void appendStyledLine(GuiState* st,
                      const std::string& timestamp,
                      const std::string& prefix,
                      const std::string& body,
                      const char* prefixTag,
                      const char* bodyTag) {
    GtkTextIter endIter;
    gtk_text_buffer_get_end_iter(st->chatBuffer, &endIter);

    if (!timestamp.empty()) {
        std::string tsStr = "[" + timestamp + "] ";
        gtk_text_buffer_insert_with_tags_by_name(st->chatBuffer, &endIter, tsStr.c_str(), -1, "meta", nullptr);
    }
    if (!prefix.empty()) {
        if (prefixTag) {
            gtk_text_buffer_insert_with_tags_by_name(st->chatBuffer, &endIter, prefix.c_str(), -1, prefixTag, nullptr);
        } else {
            gtk_text_buffer_insert(st->chatBuffer, &endIter, prefix.c_str(), -1);
        }
    }
    if (bodyTag) {
        gtk_text_buffer_insert_with_tags_by_name(st->chatBuffer, &endIter, body.c_str(), -1, bodyTag, nullptr);
    } else {
        gtk_text_buffer_insert(st->chatBuffer, &endIter, body.c_str(), -1);
    }
    gtk_text_buffer_insert(st->chatBuffer, &endIter, "\n", -1);
    scrollToBottom(st);
}

void updateControlsForConnection(GuiState* st, bool connected, bool connecting) {
    gtk_widget_set_sensitive(st->usernameEntry, !connected && !connecting);
    gtk_widget_set_sensitive(st->ipEntry, !connected && !connecting);
    gtk_widget_set_sensitive(st->portEntry, !connected && !connecting);
    gtk_widget_set_sensitive(st->connectBtn, !connected && !connecting);
    gtk_widget_set_sensitive(st->disconnectBtn, connected);
    gtk_widget_set_sensitive(st->messageEntry, connected);
    gtk_widget_set_sensitive(st->sendBtn, connected);

    st->statusState = connected ? 2 : (connecting ? 1 : 0);
    gtk_widget_queue_draw(st->statusDot);
}

gboolean onIdleMessage(gpointer userData) {
    std::unique_ptr<UiPacketEvent> ev(static_cast<UiPacketEvent*>(userData));
    if (!ev->state->alive.load()) return G_SOURCE_REMOVE;

    if (ev->pkt.type == oschat::net::PacketType::SYSTEM) {
        appendStyledLine(ev->state, ev->pkt.timestamp, "System: ", ev->pkt.body, "system", "system");
    } else {
        bool isSelf = (ev->pkt.sender == ev->state->client.username());
        appendStyledLine(ev->state,
                         ev->pkt.timestamp,
                         ev->pkt.sender + ": ",
                         ev->pkt.body,
                         isSelf ? "self" : "peer",
                         nullptr);
    }
    return G_SOURCE_REMOVE;
}

gboolean onIdleStatus(gpointer userData) {
    std::unique_ptr<UiStatusEvent> ev(static_cast<UiStatusEvent*>(userData));
    if (!ev->state->alive.load()) return G_SOURCE_REMOVE;

    ev->state->connecting.store(false);
    gtk_label_set_text(GTK_LABEL(ev->state->statusLabel), ev->text.c_str());
    updateControlsForConnection(ev->state, ev->connected, false);
    if (ev->connected) {
        gtk_widget_grab_focus(ev->state->messageEntry);
    }
    return G_SOURCE_REMOVE;
}

gboolean onIdleError(gpointer userData) {
    std::unique_ptr<UiErrorEvent> ev(static_cast<UiErrorEvent*>(userData));
    if (!ev->state->alive.load()) return G_SOURCE_REMOVE;

    ev->state->connecting.store(false);
    gtk_label_set_text(GTK_LABEL(ev->state->statusLabel), ("Error: " + ev->error).c_str());
    updateControlsForConnection(ev->state, ev->state->client.isConnected(), false);
    appendStyledLine(ev->state, oschat::net::currentTimestamp(), "Error: ", ev->error, "error", "error");
    return G_SOURCE_REMOVE;
}

void onConnectClicked(GtkWidget*, gpointer userData) {
    auto* st = static_cast<GuiState*>(userData);
    if (st->connecting.load() || st->client.isConnected()) {
        return;
    }

    std::string username = gtk_entry_get_text(GTK_ENTRY(st->usernameEntry));
    std::string ip = gtk_entry_get_text(GTK_ENTRY(st->ipEntry));
    std::string portStr = gtk_entry_get_text(GTK_ENTRY(st->portEntry));

    std::string err;
    if (!oschat::net::isValidUsername(username, err)) {
        appendStyledLine(st, oschat::net::currentTimestamp(), "Validation: ", err, "error", "error");
        gtk_label_set_text(GTK_LABEL(st->statusLabel), err.c_str());
        return;
    }
    if (oschat::net::trim(ip).empty()) {
        err = "Server IP address cannot be empty.";
        appendStyledLine(st, oschat::net::currentTimestamp(), "Validation: ", err, "error", "error");
        gtk_label_set_text(GTK_LABEL(st->statusLabel), err.c_str());
        return;
    }
    uint16_t port = 0;
    if (!oschat::net::parsePort(portStr, port, err)) {
        appendStyledLine(st, oschat::net::currentTimestamp(), "Validation: ", err, "error", "error");
        gtk_label_set_text(GTK_LABEL(st->statusLabel), err.c_str());
        return;
    }

    if (st->connectThread.joinable()) {
        st->connectThread.join();
    }

    st->connecting.store(true);
    gtk_label_set_text(GTK_LABEL(st->statusLabel), ("Connecting to " + oschat::net::trim(ip) + ":" + std::to_string(port) + "...").c_str());
    updateControlsForConnection(st, false, true);

    st->connectThread = std::thread([st, ip, port, username]() {
        std::string connErr;
        if (!st->client.connectToServer(ip, port, username, connErr)) {
            if (st->alive.load()) {
                g_idle_add(onIdleError, new UiErrorEvent{st, connErr});
            }
        }
    });
}

void onDisconnectClicked(GtkWidget*, gpointer userData) {
    auto* st = static_cast<GuiState*>(userData);
    st->client.disconnect();
}

void onSendClicked(GtkWidget*, gpointer userData) {
    auto* st = static_cast<GuiState*>(userData);
    std::string text = gtk_entry_get_text(GTK_ENTRY(st->messageEntry));
    std::string err;
    if (!st->client.sendMessage(text, err)) {
        appendStyledLine(st, oschat::net::currentTimestamp(), "Warning: ", err, "error", "error");
        return;
    }
    gtk_entry_set_text(GTK_ENTRY(st->messageEntry), "");
}

void onClearClicked(GtkWidget*, gpointer userData) {
    auto* st = static_cast<GuiState*>(userData);
    gtk_text_buffer_set_text(st->chatBuffer, "", -1);
}

gboolean onWindowDelete(GtkWidget*, GdkEvent*, gpointer userData) {
    auto* st = static_cast<GuiState*>(userData);
    st->alive.store(false);
    st->client.disconnect();
    if (st->connectThread.joinable()) {
        st->connectThread.join();
    }
    gtk_main_quit();
    return FALSE;
}

void applyCssStyling() {
    const char* css = R"(
        window {
            background-color: #f8fafc;
            font-family: "Sans";
        }
        .header-bar-box {
            background-color: #0f172a;
            color: #f8fafc;
            padding: 14px 18px;
        }
        .header-title {
            font-size: 16px;
            font-weight: 700;
            color: #ffffff;
        }
        .header-subtitle {
            font-size: 12px;
            color: #94a3b8;
        }
        .panel-box {
            background-color: #ffffff;
            border: 1px solid #cbd5e1;
            border-radius: 8px;
            padding: 12px;
        }
        .field-label {
            font-size: 12px;
            font-weight: 600;
            color: #334155;
        }
        .status-dot {
            min-width: 10px;
            min-height: 10px;
            border-radius: 5px;
        }
        .status-offline {
            background-color: #dc2626;
        }
        .status-connecting {
            background-color: #d97706;
        }
        .status-online {
            background-color: #16a34a;
        }
        .status-text {
            font-size: 12px;
            font-weight: 600;
            color: #1e293b;
        }
        textview {
            font-size: 13px;
            color: #0f172a;
            background-color: #ffffff;
        }
        button.primary-btn {
            background-image: none;
            background-color: #2563eb;
            color: #ffffff;
            font-weight: 600;
            border: 1px solid #1d4ed8;
            border-radius: 6px;
            padding: 6px 16px;
        }
        button.primary-btn:hover {
            background-image: none;
            background-color: #1d4ed8;
        }
        button.primary-btn:disabled {
            background-image: none;
            background-color: #cbd5e1;
            border-color: #cbd5e1;
            color: #475569;
        }
        button.danger-btn {
            background-image: none;
            background-color: #dc2626;
            color: #ffffff;
            font-weight: 600;
            border: 1px solid #b91c1c;
            border-radius: 6px;
            padding: 6px 16px;
        }
        button.danger-btn:hover {
            background-image: none;
            background-color: #b91c1c;
        }
        button.danger-btn:disabled {
            background-image: none;
            background-color: #e2e8f0;
            border-color: #cbd5e1;
            color: #64748b;
        }
    )";

    GtkCssProvider* provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, css, -1, nullptr);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

} // namespace

int main(int argc, char* argv[]) {
    std::signal(SIGPIPE, SIG_IGN);
    gtk_init(&argc, &argv);
    applyCssStyling();

    std::string initUser = "Student1";
    std::string initIp = "127.0.0.1";
    std::string initPort = "5555";
    bool autoConnect = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--username" && i + 1 < argc) initUser = argv[++i];
        else if (arg == "--ip" && i + 1 < argc) initIp = argv[++i];
        else if (arg == "--port" && i + 1 < argc) initPort = argv[++i];
        else if (arg == "--autoconnect") autoConnect = true;
    }

    auto state = std::make_unique<GuiState>();

    state->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(state->window), "OS Project — Network Chat (TCP Sockets & Multithreading)");
    gtk_window_set_default_size(GTK_WINDOW(state->window), 760, 560);
    g_signal_connect(state->window, "delete-event", G_CALLBACK(onWindowDelete), state.get());

    GtkWidget* rootBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(state->window), rootBox);

    // Header
    GtkWidget* headerBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(headerBox), "header-bar-box");
    GtkWidget* titleLbl = gtk_label_new("Network Chat — TCP Sockets & Multithreading");
    gtk_widget_set_halign(titleLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(titleLbl), "header-title");
    GtkWidget* subLbl = gtk_label_new("System 1: Client-Server Architecture (std::thread + POSIX TCP Sockets)");
    gtk_widget_set_halign(subLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(subLbl), "header-subtitle");
    gtk_box_pack_start(GTK_BOX(headerBox), titleLbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(headerBox), subLbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rootBox), headerBox, FALSE, FALSE, 0);

    // Main padded container
    GtkWidget* contentBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(contentBox), 14);
    gtk_box_pack_start(GTK_BOX(rootBox), contentBox, TRUE, TRUE, 0);

    // Connection configuration panel
    GtkWidget* connPanel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(connPanel), "panel-box");
    gtk_box_pack_start(GTK_BOX(contentBox), connPanel, FALSE, FALSE, 0);

    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_box_pack_start(GTK_BOX(connPanel), grid, FALSE, FALSE, 0);

    GtkWidget* userLbl = gtk_label_new("Username");
    gtk_widget_set_halign(userLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(userLbl), "field-label");
    state->usernameEntry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(state->usernameEntry), initUser.c_str());
    gtk_widget_set_hexpand(state->usernameEntry, TRUE);

    GtkWidget* ipLbl = gtk_label_new("Server IP");
    gtk_widget_set_halign(ipLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(ipLbl), "field-label");
    state->ipEntry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(state->ipEntry), initIp.c_str());
    gtk_widget_set_hexpand(state->ipEntry, TRUE);

    GtkWidget* portLbl = gtk_label_new("Port");
    gtk_widget_set_halign(portLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(portLbl), "field-label");
    state->portEntry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(state->portEntry), initPort.c_str());
    gtk_entry_set_width_chars(GTK_ENTRY(state->portEntry), 8);

    state->connectBtn = gtk_button_new_with_label("Connect");
    gtk_style_context_add_class(gtk_widget_get_style_context(state->connectBtn), "primary-btn");
    g_signal_connect(state->connectBtn, "clicked", G_CALLBACK(onConnectClicked), state.get());

    state->disconnectBtn = gtk_button_new_with_label("Disconnect");
    gtk_style_context_add_class(gtk_widget_get_style_context(state->disconnectBtn), "danger-btn");
    g_signal_connect(state->disconnectBtn, "clicked", G_CALLBACK(onDisconnectClicked), state.get());

    gtk_grid_attach(GTK_GRID(grid), userLbl, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), ipLbl, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), portLbl, 2, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->usernameEntry, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->ipEntry, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->portEntry, 2, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->connectBtn, 3, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->disconnectBtn, 4, 1, 1, 1);

    // Status row
    GtkWidget* statusRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    state->statusDot = gtk_drawing_area_new();
    gtk_widget_set_size_request(state->statusDot, 12, 12);
    gtk_widget_set_valign(state->statusDot, GTK_ALIGN_CENTER);
    g_signal_connect(state->statusDot, "draw", G_CALLBACK(onDrawStatusDot), state.get());

    state->statusLabel = gtk_label_new("Disconnected — Enter Server IP & Port, then click Connect.");
    gtk_widget_set_halign(state->statusLabel, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(state->statusLabel), "status-text");

    state->clearBtn = gtk_button_new_with_label("Clear Chat");
    g_signal_connect(state->clearBtn, "clicked", G_CALLBACK(onClearClicked), state.get());

    gtk_box_pack_start(GTK_BOX(statusRow), state->statusDot, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(statusRow), state->statusLabel, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(statusRow), state->clearBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(connPanel), statusRow, FALSE, FALSE, 0);

    // Chat history area
    GtkWidget* scrolled = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scrolled), GTK_SHADOW_IN);

    state->chatView = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(state->chatView), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(state->chatView), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(state->chatView), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(state->chatView), 10);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(state->chatView), 10);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(state->chatView), 8);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(state->chatView), 8);

    state->chatBuffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(state->chatView));
    gtk_text_buffer_create_tag(state->chatBuffer, "meta", "foreground", "#64748b", "scale", 0.9, nullptr);
    gtk_text_buffer_create_tag(state->chatBuffer, "self", "foreground", "#1d4ed8", "weight", PANGO_WEIGHT_BOLD, nullptr);
    gtk_text_buffer_create_tag(state->chatBuffer, "peer", "foreground", "#0f766e", "weight", PANGO_WEIGHT_BOLD, nullptr);
    gtk_text_buffer_create_tag(state->chatBuffer, "system", "foreground", "#475569", "style", PANGO_STYLE_ITALIC, nullptr);
    gtk_text_buffer_create_tag(state->chatBuffer, "error", "foreground", "#dc2626", "weight", PANGO_WEIGHT_BOLD, nullptr);

    gtk_container_add(GTK_CONTAINER(scrolled), state->chatView);
    gtk_box_pack_start(GTK_BOX(contentBox), scrolled, TRUE, TRUE, 0);

    // Message input bar
    GtkWidget* msgBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    state->messageEntry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(state->messageEntry), "Type a message and press Enter or click Send...");
    g_signal_connect(state->messageEntry, "activate", G_CALLBACK(onSendClicked), state.get());

    state->sendBtn = gtk_button_new_with_label("Send");
    gtk_style_context_add_class(gtk_widget_get_style_context(state->sendBtn), "primary-btn");
    g_signal_connect(state->sendBtn, "clicked", G_CALLBACK(onSendClicked), state.get());

    gtk_box_pack_start(GTK_BOX(msgBox), state->messageEntry, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(msgBox), state->sendBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(contentBox), msgBox, FALSE, FALSE, 0);

    // Wire NetworkClient callbacks safely to GTK UI thread via g_idle_add
    GuiState* stPtr = state.get();
    state->client.setMessageCallback([stPtr](const oschat::net::ChatPacket& pkt) {
        if (stPtr->alive.load()) {
            g_idle_add(onIdleMessage, new UiPacketEvent{stPtr, pkt});
        }
    });
    state->client.setStatusCallback([stPtr](bool connected, const std::string& statusText) {
        if (stPtr->alive.load()) {
            g_idle_add(onIdleStatus, new UiStatusEvent{stPtr, connected, statusText});
        }
    });
    state->client.setErrorCallback([stPtr](const std::string& errText) {
        if (stPtr->alive.load()) {
            g_idle_add(onIdleError, new UiErrorEvent{stPtr, errText});
        }
    });

    updateControlsForConnection(state.get(), false, false);
    gtk_widget_show_all(state->window);

    if (autoConnect) {
        onConnectClicked(nullptr, state.get());
    }

    gtk_main();

    state->alive.store(false);
    state->client.disconnect();
    if (state->connectThread.joinable()) {
        state->connectThread.join();
    }
    return 0;
}
