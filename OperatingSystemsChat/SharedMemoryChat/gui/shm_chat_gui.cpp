#include "../ipc/shm_chat_manager.hpp"
#include <atomic>
#include <gtk/gtk.h>
#include <memory>
#include <string>
#include <unistd.h>

namespace {

struct ShmGuiState {
    oschat::shm::ShmChatManager manager;
    GtkWidget* window{nullptr};
    GtkWidget* usernameEntry{nullptr};
    GtkWidget* shmNameEntry{nullptr};
    GtkWidget* joinBtn{nullptr};
    GtkWidget* leaveBtn{nullptr};
    GtkWidget* statusDot{nullptr};
    GtkWidget* statusLabel{nullptr};
    GtkWidget* chatView{nullptr};
    GtkTextBuffer* chatBuffer{nullptr};
    GtkWidget* messageEntry{nullptr};
    GtkWidget* sendBtn{nullptr};
    GtkWidget* clearBtn{nullptr};
    std::atomic<bool> alive{true};
    bool isJoined{false};
};

gboolean onDrawStatusDot(GtkWidget* widget, cairo_t* cr, gpointer userData) {
    auto* st = static_cast<ShmGuiState*>(userData);
    GtkAllocation alloc;
    gtk_widget_get_allocation(widget, &alloc);
    double cx = alloc.width / 2.0;
    double cy = alloc.height / 2.0;
    double r = std::min(cx, cy) - 1.0;

    if (st->isJoined) {
        cairo_set_source_rgb(cr, 0.086, 0.639, 0.290); // #16a34a
    } else {
        cairo_set_source_rgb(cr, 0.863, 0.149, 0.149); // #dc2626
    }
    cairo_arc(cr, cx, cy, r, 0, 2 * G_PI);
    cairo_fill(cr);
    return FALSE;
}

struct UiShmMsgEvent {
    ShmGuiState* state;
    oschat::shm::ChatEvent ev;
};

struct UiShmStatusEvent {
    ShmGuiState* state;
    bool joined;
    std::string text;
};

struct UiShmErrorEvent {
    ShmGuiState* state;
    std::string err;
};

void scrollToBottom(ShmGuiState* st) {
    GtkTextIter endIter;
    gtk_text_buffer_get_end_iter(st->chatBuffer, &endIter);
    GtkTextMark* mark = gtk_text_buffer_get_insert(st->chatBuffer);
    gtk_text_buffer_place_cursor(st->chatBuffer, &endIter);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(st->chatView), mark);
}

void appendStyledLine(ShmGuiState* st,
                      const std::string& timestamp,
                      const std::string& prefix,
                      const std::string& body,
                      const char* prefixTag,
                      const char* bodyTag) {
    GtkTextIter endIter;
    gtk_text_buffer_get_end_iter(st->chatBuffer, &endIter);

    if (!timestamp.empty()) {
        std::string ts = "[" + timestamp + "] ";
        gtk_text_buffer_insert_with_tags_by_name(st->chatBuffer, &endIter, ts.c_str(), -1, "meta", nullptr);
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

void updateControlsForState(ShmGuiState* st, bool joined) {
    gtk_widget_set_sensitive(st->usernameEntry, !joined);
    gtk_widget_set_sensitive(st->shmNameEntry, !joined);
    gtk_widget_set_sensitive(st->joinBtn, !joined);
    gtk_widget_set_sensitive(st->leaveBtn, joined);
    gtk_widget_set_sensitive(st->messageEntry, joined);
    gtk_widget_set_sensitive(st->sendBtn, joined);

    st->isJoined = joined;
    gtk_widget_queue_draw(st->statusDot);
}

gboolean onIdleShmMessage(gpointer userData) {
    std::unique_ptr<UiShmMsgEvent> data(static_cast<UiShmMsgEvent*>(userData));
    if (!data->state->alive.load()) return G_SOURCE_REMOVE;

    if (data->ev.isSystem) {
        appendStyledLine(data->state, data->ev.timestamp, "IPC System: ", data->ev.text, "system", "system");
    } else {
        bool isSelf = (data->ev.senderPid == static_cast<int32_t>(::getpid()) &&
                       data->ev.sender == data->state->manager.username());
        std::string senderPrefix = data->ev.sender + " (PID " + std::to_string(data->ev.senderPid) + "): ";
        appendStyledLine(data->state,
                         data->ev.timestamp,
                         senderPrefix,
                         data->ev.text,
                         isSelf ? "self" : "peer",
                         nullptr);
    }
    return G_SOURCE_REMOVE;
}

gboolean onIdleShmStatus(gpointer userData) {
    std::unique_ptr<UiShmStatusEvent> data(static_cast<UiShmStatusEvent*>(userData));
    if (!data->state->alive.load()) return G_SOURCE_REMOVE;

    gtk_label_set_text(GTK_LABEL(data->state->statusLabel), data->text.c_str());
    updateControlsForState(data->state, data->joined);
    if (data->joined) {
        gtk_widget_grab_focus(data->state->messageEntry);
    }
    return G_SOURCE_REMOVE;
}

gboolean onIdleShmError(gpointer userData) {
    std::unique_ptr<UiShmErrorEvent> data(static_cast<UiShmErrorEvent*>(userData));
    if (!data->state->alive.load()) return G_SOURCE_REMOVE;

    gtk_label_set_text(GTK_LABEL(data->state->statusLabel), ("Error: " + data->err).c_str());
    appendStyledLine(data->state, oschat::shm::currentTimestamp(), "Error: ", data->err, "error", "error");
    return G_SOURCE_REMOVE;
}

void onJoinClicked(GtkWidget*, gpointer userData) {
    auto* st = static_cast<ShmGuiState*>(userData);
    std::string user = gtk_entry_get_text(GTK_ENTRY(st->usernameEntry));
    std::string shmName = gtk_entry_get_text(GTK_ENTRY(st->shmNameEntry));

    std::string err;
    if (!st->manager.join(shmName, user, err)) {
        gtk_label_set_text(GTK_LABEL(st->statusLabel), ("Error: " + err).c_str());
        appendStyledLine(st, oschat::shm::currentTimestamp(), "Error: ", err, "error", "error");
    }
}

void onLeaveClicked(GtkWidget*, gpointer userData) {
    auto* st = static_cast<ShmGuiState*>(userData);
    st->manager.leave();
}

void onSendClicked(GtkWidget*, gpointer userData) {
    auto* st = static_cast<ShmGuiState*>(userData);
    std::string msg = gtk_entry_get_text(GTK_ENTRY(st->messageEntry));
    std::string err;
    if (!st->manager.sendMessage(msg, err)) {
        appendStyledLine(st, oschat::shm::currentTimestamp(), "Warning: ", err, "error", "error");
        return;
    }
    gtk_entry_set_text(GTK_ENTRY(st->messageEntry), "");
}

void onClearClicked(GtkWidget*, gpointer userData) {
    auto* st = static_cast<ShmGuiState*>(userData);
    gtk_text_buffer_set_text(st->chatBuffer, "", -1);
}

gboolean onWindowDelete(GtkWidget*, GdkEvent*, gpointer userData) {
    auto* st = static_cast<ShmGuiState*>(userData);
    st->alive.store(false);
    st->manager.leave();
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
            background-color: #0f766e;
            color: #ffffff;
            font-weight: 600;
            border: 1px solid #0d5c56;
            border-radius: 6px;
            padding: 6px 16px;
        }
        button.primary-btn:hover {
            background-image: none;
            background-color: #0d5c56;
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
    gtk_init(&argc, &argv);
    applyCssStyling();

    std::string initUser = "Process-" + std::to_string(::getpid());
    std::string initShm = oschat::shm::DEFAULT_SHM_NAME;
    bool autoJoin = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--username" && i + 1 < argc) initUser = argv[++i];
        else if (arg == "--shm" && i + 1 < argc) initShm = argv[++i];
        else if (arg == "--autojoin") autoJoin = true;
    }

    auto state = std::make_unique<ShmGuiState>();

    state->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(state->window), "OS Project — Shared Memory Chat (POSIX shm + Semaphores)");
    gtk_window_set_default_size(GTK_WINDOW(state->window), 740, 540);
    g_signal_connect(state->window, "delete-event", G_CALLBACK(onWindowDelete), state.get());

    GtkWidget* rootBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(state->window), rootBox);

    // Header
    GtkWidget* headerBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(headerBox), "header-bar-box");
    GtkWidget* titleLbl = gtk_label_new("Shared Memory Chat — IPC & Semaphore Synchronization");
    gtk_widget_set_halign(titleLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(titleLbl), "header-title");
    GtkWidget* subLbl = gtk_label_new("System 2: Same-Machine Inter-Process Communication (shm_open + mmap + POSIX sem_open)");
    gtk_widget_set_halign(subLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(subLbl), "header-subtitle");
    gtk_box_pack_start(GTK_BOX(headerBox), titleLbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(headerBox), subLbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rootBox), headerBox, FALSE, FALSE, 0);

    // Content
    GtkWidget* contentBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(contentBox), 14);
    gtk_box_pack_start(GTK_BOX(rootBox), contentBox, TRUE, TRUE, 0);

    // Join Panel
    GtkWidget* panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_style_context_add_class(gtk_widget_get_style_context(panel), "panel-box");
    gtk_box_pack_start(GTK_BOX(contentBox), panel, FALSE, FALSE, 0);

    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_box_pack_start(GTK_BOX(panel), grid, FALSE, FALSE, 0);

    GtkWidget* userLbl = gtk_label_new("Username");
    gtk_widget_set_halign(userLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(userLbl), "field-label");
    state->usernameEntry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(state->usernameEntry), initUser.c_str());
    gtk_widget_set_hexpand(state->usernameEntry, TRUE);

    GtkWidget* shmLbl = gtk_label_new("Shared Memory Segment");
    gtk_widget_set_halign(shmLbl, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(shmLbl), "field-label");
    state->shmNameEntry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(state->shmNameEntry), initShm.c_str());
    gtk_widget_set_hexpand(state->shmNameEntry, TRUE);

    state->joinBtn = gtk_button_new_with_label("Join / Connect");
    gtk_style_context_add_class(gtk_widget_get_style_context(state->joinBtn), "primary-btn");
    g_signal_connect(state->joinBtn, "clicked", G_CALLBACK(onJoinClicked), state.get());

    state->leaveBtn = gtk_button_new_with_label("Disconnect");
    gtk_style_context_add_class(gtk_widget_get_style_context(state->leaveBtn), "danger-btn");
    g_signal_connect(state->leaveBtn, "clicked", G_CALLBACK(onLeaveClicked), state.get());

    gtk_grid_attach(GTK_GRID(grid), userLbl, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), shmLbl, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->usernameEntry, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->shmNameEntry, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->joinBtn, 2, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), state->leaveBtn, 3, 1, 1, 1);

    // Status row
    GtkWidget* statusRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    state->statusDot = gtk_drawing_area_new();
    gtk_widget_set_size_request(state->statusDot, 12, 12);
    gtk_widget_set_valign(state->statusDot, GTK_ALIGN_CENTER);
    g_signal_connect(state->statusDot, "draw", G_CALLBACK(onDrawStatusDot), state.get());

    state->statusLabel = gtk_label_new("Detached — Enter a Username and click Join / Connect.");
    gtk_widget_set_halign(state->statusLabel, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(state->statusLabel), "status-text");

    state->clearBtn = gtk_button_new_with_label("Clear Chat");
    g_signal_connect(state->clearBtn, "clicked", G_CALLBACK(onClearClicked), state.get());

    gtk_box_pack_start(GTK_BOX(statusRow), state->statusDot, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(statusRow), state->statusLabel, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(statusRow), state->clearBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(panel), statusRow, FALSE, FALSE, 0);

    // Chat history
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
    gtk_text_buffer_create_tag(state->chatBuffer, "self", "foreground", "#0f766e", "weight", PANGO_WEIGHT_BOLD, nullptr);
    gtk_text_buffer_create_tag(state->chatBuffer, "peer", "foreground", "#1d4ed8", "weight", PANGO_WEIGHT_BOLD, nullptr);
    gtk_text_buffer_create_tag(state->chatBuffer, "system", "foreground", "#475569", "style", PANGO_STYLE_ITALIC, nullptr);
    gtk_text_buffer_create_tag(state->chatBuffer, "error", "foreground", "#dc2626", "weight", PANGO_WEIGHT_BOLD, nullptr);

    gtk_container_add(GTK_CONTAINER(scrolled), state->chatView);
    gtk_box_pack_start(GTK_BOX(contentBox), scrolled, TRUE, TRUE, 0);

    // Message input
    GtkWidget* msgBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    state->messageEntry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(state->messageEntry), "Write message to shared memory and press Enter or click Send...");
    g_signal_connect(state->messageEntry, "activate", G_CALLBACK(onSendClicked), state.get());

    state->sendBtn = gtk_button_new_with_label("Send");
    gtk_style_context_add_class(gtk_widget_get_style_context(state->sendBtn), "primary-btn");
    g_signal_connect(state->sendBtn, "clicked", G_CALLBACK(onSendClicked), state.get());

    gtk_box_pack_start(GTK_BOX(msgBox), state->messageEntry, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(msgBox), state->sendBtn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(contentBox), msgBox, FALSE, FALSE, 0);

    ShmGuiState* stPtr = state.get();
    state->manager.setMessageCallback([stPtr](const oschat::shm::ChatEvent& ev) {
        if (stPtr->alive.load()) {
            g_idle_add(onIdleShmMessage, new UiShmMsgEvent{stPtr, ev});
        }
    });
    state->manager.setStatusCallback([stPtr](bool joined, const std::string& statusText) {
        if (stPtr->alive.load()) {
            g_idle_add(onIdleShmStatus, new UiShmStatusEvent{stPtr, joined, statusText});
        }
    });
    state->manager.setErrorCallback([stPtr](const std::string& errText) {
        if (stPtr->alive.load()) {
            g_idle_add(onIdleShmError, new UiShmErrorEvent{stPtr, errText});
        }
    });

    updateControlsForState(state.get(), false);
    gtk_widget_show_all(state->window);

    if (autoJoin) {
        onJoinClicked(nullptr, state.get());
    }

    gtk_main();

    state->alive.store(false);
    state->manager.leave();
    return 0;
}
