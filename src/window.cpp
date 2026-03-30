#include "window.h"
#include <format>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>

namespace week {

Window::Window(GtkApplication* app) : app_(app) {
    window_ = GTK_WINDOW(gtk_application_window_new(app));
    gtk_window_set_title(window_, APP_NAME);
    gtk_window_set_default_size(window_, 640, 480);
    gtk_window_set_resizable(window_, TRUE);

    build_ui();
    build_recording_window();
    create_border_windows();
    apply_transparency();
}

void Window::present() {
    gtk_window_present(window_);
}

void Window::apply_transparency() {
    auto* css_provider = gtk_css_provider_new();
    const char* css =
        ".content-area {"
        "  background: alpha(@window_bg_color, 0.08);"
        "  border: 3px dashed alpha(@accent_color, 0.6);"
        "  border-radius: 6px;"
        "  margin: 4px;"
        "}"
        ".controls-bar {"
        "  padding: 6px 12px;"
        "}"
        ".recording-controls {"
        "  padding: 6px 12px;"
        "}"
        ".timer-label {"
        "  font-size: 18px;"
        "  font-weight: bold;"
        "  font-variant-numeric: tabular-nums;"
        "}";

    gtk_css_provider_load_from_string(css_provider, css);
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(css_provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION
    );
    g_object_unref(css_provider);
}

void Window::build_ui() {
    auto* overlay = gtk_overlay_new();

    // area central transparente (define la region de captura)
    auto* content_area = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(content_area, "content-area");
    gtk_widget_set_vexpand(content_area, TRUE);
    gtk_widget_set_hexpand(content_area, TRUE);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), content_area);

    // stack de controles en la parte inferior
    stack_ = GTK_STACK(gtk_stack_new());
    gtk_stack_set_transition_type(stack_, GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(stack_, 150);
    gtk_widget_set_valign(GTK_WIDGET(stack_), GTK_ALIGN_END);
    gtk_widget_set_halign(GTK_WIDGET(stack_), GTK_ALIGN_CENTER);

    // --- pagina idle: controles de configuracion ---
    {
        auto* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_widget_add_css_class(bar, "controls-bar");

        // formato
        auto* format_model = gtk_string_list_new(nullptr);
        gtk_string_list_append(format_model, "GIF");
        gtk_string_list_append(format_model, "MP4");
        gtk_string_list_append(format_model, "WebM");
        format_row_ = gtk_drop_down_new(G_LIST_MODEL(format_model), nullptr);
        gtk_widget_set_valign(format_row_, GTK_ALIGN_CENTER);

        // fps
        fps_row_ = gtk_spin_button_new_with_range(1, 60, 1);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(fps_row_), DEFAULT_FPS);
        gtk_widget_set_valign(fps_row_, GTK_ALIGN_CENTER);
        gtk_widget_set_tooltip_text(fps_row_, "Framerate");

        // gif fps
        gif_fps_row_ = gtk_spin_button_new_with_range(1, 30, 1);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(gif_fps_row_), DEFAULT_GIF_FPS);
        gtk_widget_set_valign(gif_fps_row_, GTK_ALIGN_CENTER);
        gtk_widget_set_tooltip_text(gif_fps_row_, "GIF Framerate");

        // mostrar gif fps solo cuando formato es GIF
        g_signal_connect(format_row_, "notify::selected", G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer data) {
            auto* self = static_cast<Window*>(data);
            auto selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
            gtk_widget_set_visible(self->gif_fps_row_, selected == 0);
        }), this);

        // boton record
        auto* record_btn = gtk_button_new_with_label("Record");
        gtk_widget_add_css_class(record_btn, "suggested-action");
        gtk_widget_add_css_class(record_btn, "pill");
        gtk_widget_set_valign(record_btn, GTK_ALIGN_CENTER);

        g_signal_connect(record_btn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
            auto* self = static_cast<Window*>(data);
            if (!self->on_record) return;

            auto selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(self->format_row_));
            auto format = static_cast<OutputFormat>(selected);
            auto fps = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(self->fps_row_));
            auto gif_fps = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(self->gif_fps_row_));
            self->on_record(format, fps, gif_fps);
        }), this);

        gtk_box_append(GTK_BOX(bar), format_row_);
        gtk_box_append(GTK_BOX(bar), fps_row_);
        gtk_box_append(GTK_BOX(bar), gif_fps_row_);
        gtk_box_append(GTK_BOX(bar), record_btn);

        gtk_stack_add_named(stack_, bar, "idle");
    }

    // (recording usa una ventana flotante separada, ver build_recording_window)

    // --- pagina converting: spinner ---
    {
        auto* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_widget_add_css_class(bar, "controls-bar");

        converting_spinner_ = GTK_SPINNER(gtk_spinner_new());
        gtk_widget_set_size_request(GTK_WIDGET(converting_spinner_), 24, 24);

        auto* label = gtk_label_new("Converting...");

        auto* cancel_btn = gtk_button_new_with_label("Cancel");
        gtk_widget_set_valign(cancel_btn, GTK_ALIGN_CENTER);
        g_signal_connect(cancel_btn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
            auto* self = static_cast<Window*>(data);
            if (self->on_cancel) self->on_cancel();
        }), this);

        gtk_box_append(GTK_BOX(bar), GTK_WIDGET(converting_spinner_));
        gtk_box_append(GTK_BOX(bar), label);
        gtk_box_append(GTK_BOX(bar), cancel_btn);

        gtk_stack_add_named(stack_, bar, "converting");
    }

    // --- pagina done: save/discard ---
    {
        auto* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_widget_add_css_class(bar, "controls-bar");

        auto* done_label = gtk_label_new("Done!");

        auto* save_btn = gtk_button_new_with_label("Save As...");
        gtk_widget_add_css_class(save_btn, "suggested-action");
        gtk_widget_add_css_class(save_btn, "pill");
        gtk_widget_set_valign(save_btn, GTK_ALIGN_CENTER);
        g_signal_connect(save_btn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
            auto* self = static_cast<Window*>(data);
            if (self->on_save) self->on_save("");
        }), this);

        auto* discard_btn = gtk_button_new_with_label("Discard");
        gtk_widget_add_css_class(discard_btn, "pill");
        gtk_widget_set_valign(discard_btn, GTK_ALIGN_CENTER);
        g_signal_connect(discard_btn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
            auto* self = static_cast<Window*>(data);
            if (self->on_discard) self->on_discard();
        }), this);

        gtk_box_append(GTK_BOX(bar), done_label);
        gtk_box_append(GTK_BOX(bar), save_btn);
        gtk_box_append(GTK_BOX(bar), discard_btn);

        gtk_stack_add_named(stack_, bar, "done");
    }

    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), GTK_WIDGET(stack_));
    gtk_window_set_child(window_, overlay);

    set_state(AppState::IDLE);
}

void Window::build_recording_window() {
    // ventana flotante pequena que solo muestra timer + stop durante la grabacion
    recording_window_ = GTK_WINDOW(gtk_window_new());
    gtk_window_set_application(recording_window_, app_);
    gtk_window_set_title(recording_window_, "week-recording");
    gtk_window_set_default_size(recording_window_, 200, -1);
    gtk_window_set_resizable(recording_window_, FALSE);
    gtk_window_set_decorated(recording_window_, FALSE);

    auto* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_start(bar, 12);
    gtk_widget_set_margin_end(bar, 12);
    gtk_widget_set_margin_top(bar, 8);
    gtk_widget_set_margin_bottom(bar, 8);

    // indicador rojo de grabacion
    auto* rec_icon = gtk_label_new(nullptr);
    gtk_label_set_markup(GTK_LABEL(rec_icon), "<span foreground='#ff4444' font_weight='bold'>REC</span>");

    timer_label_ = GTK_LABEL(gtk_label_new("00:00"));
    gtk_widget_add_css_class(GTK_WIDGET(timer_label_), "timer-label");

    auto* stop_btn = gtk_button_new_with_label("Stop");
    gtk_widget_add_css_class(stop_btn, "destructive-action");
    gtk_widget_add_css_class(stop_btn, "pill");
    g_signal_connect(stop_btn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer data) {
        auto* self = static_cast<Window*>(data);
        if (self->on_stop) self->on_stop();
    }), this);

    gtk_box_append(GTK_BOX(bar), rec_icon);
    gtk_box_append(GTK_BOX(bar), GTK_WIDGET(timer_label_));
    gtk_box_append(GTK_BOX(bar), stop_btn);

    gtk_window_set_child(recording_window_, bar);
}

static std::string run_command(const char* cmd) {
    FILE* pipe = popen(cmd, "r");
    if (!pipe) return "";
    char buffer[4096];
    std::string output;
    while (fgets(buffer, sizeof(buffer), pipe)) {
        output += buffer;
    }
    pclose(pipe);
    return output;
}

static std::pair<int, int> find_json_array(const std::string& json, const std::string& key) {
    auto pos = json.find("\"" + key + "\"");
    if (pos == std::string::npos) return {0, 0};
    pos = json.find('[', pos);
    if (pos == std::string::npos) return {0, 0};
    int a = 0, b = 0;
    if (sscanf(json.c_str() + pos, "[%d,%d]", &a, &b) == 2) {
        return {a, b};
    }
    return {0, 0};
}

static int find_json_int(const std::string& json, const std::string& key) {
    auto search = "\"" + key + "\"";
    auto pos = json.find(search);
    if (pos == std::string::npos) return -1;
    pos = json.find(':', pos + search.size());
    if (pos == std::string::npos) return -1;
    pos++;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) pos++;
    int val = 0;
    if (sscanf(json.c_str() + pos, "%d", &val) == 1) return val;
    return -1;
}

void Window::create_border_windows() {
    auto* css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css,
        ".week-border { background: #ff4444; }");
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(),
        GTK_STYLE_PROVIDER(css),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1
    );
    g_object_unref(css);

    for (int i = 0; i < 4; i++) {
        border_windows_[i] = GTK_WINDOW(gtk_window_new());
        gtk_window_set_application(border_windows_[i], app_);
        auto title = std::format("week-border-{}", i);
        gtk_window_set_title(border_windows_[i], title.c_str());
        gtk_window_set_decorated(border_windows_[i], FALSE);
        gtk_window_set_resizable(border_windows_[i], FALSE);
        gtk_window_set_default_size(border_windows_[i], 3, 3);
        auto* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_widget_add_css_class(box, "week-border");
        gtk_widget_set_hexpand(box, TRUE);
        gtk_widget_set_vexpand(box, TRUE);
        gtk_window_set_child(border_windows_[i], box);
    }
}

void Window::show_border(const CaptureRegion& region) {
    // posicionar los 4 bordes usando hyprctl (coordenadas absolutas del monitor)
    // primero mostrar las ventanas para que hyprctl las encuentre
    constexpr int BORDER = 3;

    // calcular posicion absoluta del monitor que contiene la ventana
    auto mon_json = run_command("hyprctl monitors -j");
    // buscar el monitor con las coordenadas que coincidan
    // usar el monitor 0 por ahora, mejorar despues
    auto win_json = run_command("hyprctl activewindow -j");
    int monitor_id = find_json_int(win_json, "monitor");

    int mon_x = 0, mon_y = 0;
    auto pos = mon_json.find(std::format("\"id\": {}", monitor_id));
    if (pos != std::string::npos) {
        auto block_start = mon_json.rfind('{', pos);
        auto block_end = mon_json.find('}', pos);
        if (block_start != std::string::npos && block_end != std::string::npos) {
            auto block = mon_json.substr(block_start, block_end - block_start + 1);
            mon_x = find_json_int(block, "x");
            mon_y = find_json_int(block, "y");
        }
    }

    // coordenadas absolutas de la region de captura
    int abs_x = mon_x + region.x;
    int abs_y = mon_y + region.y;
    int w = region.width;
    int h = region.height;

    for (int i = 0; i < 4; i++) {
        gtk_widget_set_visible(GTK_WIDGET(border_windows_[i]), TRUE);
        gtk_window_present(border_windows_[i]);
    }

    // dar tiempo a hyprland para registrar las ventanas
    // usar un timeout para posicionar despues de que aparezcan
    struct BorderPos { int abs_x, abs_y, w, h; };
    auto* bp = new BorderPos{abs_x, abs_y, w, h};

    g_timeout_add(200, +[](gpointer data) -> gboolean {
        auto* bp = static_cast<BorderPos*>(data);
        int ax = bp->abs_x, ay = bp->abs_y, bw = bp->w, bh = bp->h;
        constexpr int B = 3;

        auto run = [](const std::string& cmd) { system(cmd.c_str()); };

        // posiciones: top, bottom, left, right
        struct { int w, h, x, y; } sides[4] = {
            {bw + B * 2, B, ax - B, ay - B},       // top
            {bw + B * 2, B, ax - B, ay + bh},       // bottom
            {B, bh, ax - B, ay},                      // left
            {B, bh, ax + bw, ay},                     // right
        };

        for (int i = 0; i < 4; i++) {
            auto title = std::format("title:week-border-{}", i);
            run(std::format("hyprctl dispatch resizewindowpixel 'exact {} {},{}'",
                sides[i].w, sides[i].h, title));
            run(std::format("hyprctl dispatch movewindowpixel 'exact {} {},{}'",
                sides[i].x, sides[i].y, title));
            run(std::format("hyprctl setprop '{}' nofocus 1", title));
        }

        delete bp;
        return G_SOURCE_REMOVE;
    }, bp);
}

void Window::hide_border() {
    for (int i = 0; i < 4; i++) {
        if (border_windows_[i]) {
            gtk_widget_set_visible(GTK_WIDGET(border_windows_[i]), FALSE);
        }
    }
}

void Window::hide() {
    gtk_widget_set_visible(GTK_WIDGET(window_), FALSE);
}

void Window::show_main() {
    hide_border();
    gtk_widget_set_visible(GTK_WIDGET(recording_window_), FALSE);
    gtk_widget_set_visible(GTK_WIDGET(window_), TRUE);
    gtk_window_present(window_);
}

void Window::show_recording_bar(const CaptureRegion& region) {
    gtk_widget_set_visible(GTK_WIDGET(window_), FALSE);
    gtk_label_set_text(timer_label_, "00:00");
    gtk_widget_set_visible(GTK_WIDGET(recording_window_), TRUE);
    gtk_window_present(recording_window_);
    show_border(region);
}

CaptureRegion Window::get_capture_region() const {
    CaptureRegion region;

    // obtener ventana activa (posicion absoluta y monitor)
    auto win_json = run_command("hyprctl activewindow -j");
    auto [win_x, win_y] = find_json_array(win_json, "at");
    auto [win_w, win_h] = find_json_array(win_json, "size");
    int monitor_id = find_json_int(win_json, "monitor");

    // obtener posicion y tamano del monitor
    auto monitors_json = run_command("hyprctl monitors -j");

    // buscar el monitor con el id correcto
    int mon_x = 0, mon_y = 0, mon_w = 1920, mon_h = 1080;

    // parsear array de monitores: buscar "id": N y luego sus campos
    auto pos = monitors_json.find(std::format("\"id\": {}", monitor_id));
    if (pos != std::string::npos) {
        // extraer el bloque del monitor (retroceder al '{' anterior)
        auto block_start = monitors_json.rfind('{', pos);
        auto block_end = monitors_json.find('}', pos);
        if (block_start != std::string::npos && block_end != std::string::npos) {
            auto block = monitors_json.substr(block_start, block_end - block_start + 1);
            mon_x = find_json_int(block, "x");
            mon_y = find_json_int(block, "y");
            mon_w = find_json_int(block, "width");
            mon_h = find_json_int(block, "height");
        }
    }

    // coordenadas relativas al monitor
    region.x = win_x - mon_x;
    region.y = win_y - mon_y;
    region.width = win_w > 0 ? win_w : 640;
    region.height = win_h > 0 ? win_h : 480;
    region.monitor_width = mon_w > 0 ? mon_w : 1920;
    region.monitor_height = mon_h > 0 ? mon_h : 1080;

    return region;
}

void Window::set_state(AppState state) {
    current_state_ = state;
    switch (state) {
        case AppState::IDLE:
            gtk_stack_set_visible_child_name(stack_, "idle");
            break;
        case AppState::PORTAL_SELECTING:
        case AppState::RECORDING:
        case AppState::STOPPING:
            // estos estados se manejan con hide/show_recording_bar/show_main
            break;
        case AppState::CONVERTING:
            gtk_stack_set_visible_child_name(stack_, "converting");
            gtk_spinner_set_spinning(converting_spinner_, TRUE);
            break;
        case AppState::DONE:
            gtk_stack_set_visible_child_name(stack_, "done");
            gtk_spinner_set_spinning(converting_spinner_, FALSE);
            break;
    }
}

void Window::update_timer(double seconds) {
    int mins = static_cast<int>(seconds) / 60;
    int secs = static_cast<int>(seconds) % 60;
    auto text = std::format("{:02d}:{:02d}", mins, secs);
    gtk_label_set_text(timer_label_, text.c_str());
}

void Window::show_error(const std::string& message) {
    // mostrar error temporalmente en el titulo
    gtk_window_set_title(window_, message.c_str());
    g_timeout_add(3000, +[](gpointer data) -> gboolean {
        gtk_window_set_title(GTK_WINDOW(data), APP_NAME);
        return G_SOURCE_REMOVE;
    }, window_);
}

void Window::show_save_dialog(OutputFormat format) {
    auto* dialog = gtk_file_dialog_new();

    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    auto* tm = std::localtime(&time);
    auto filename = std::format("week_{:04d}{:02d}{:02d}_{:02d}{:02d}{:02d}{}",
        tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
        tm->tm_hour, tm->tm_min, tm->tm_sec,
        format_extension(format));

    gtk_file_dialog_set_initial_name(dialog, filename.c_str());

    auto* filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    auto* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, format_label(format));
    gtk_file_filter_add_suffix(filter, format_extension(format) + 1);
    g_list_store_append(filters, filter);
    g_object_unref(filter);
    gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
    g_object_unref(filters);

    gtk_file_dialog_save(dialog, window_, nullptr,
        +[](GObject* source, GAsyncResult* result, gpointer data) {
            auto* self = static_cast<Window*>(data);
            GError* error = nullptr;
            auto* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, &error);

            if (error) {
                g_error_free(error);
                if (self->on_discard) self->on_discard();
                return;
            }

            auto* path = g_file_get_path(file);
            if (self->on_save && path) {
                self->on_save(path);
            }
            g_free(path);
            g_object_unref(file);
        }, this);

    g_object_unref(dialog);
}

} // namespace week
