#pragma once

#include "config.h"
#include <adwaita.h>
#include <gtk/gtk.h>
#include <functional>
#include <string>

namespace week {

// region de captura relativa al monitor
struct CaptureRegion {
    int x = 0;            // offset relativo al monitor
    int y = 0;
    int width = 640;
    int height = 480;
    int monitor_width = 1920;
    int monitor_height = 1080;
};

// ventana transparente que actua como marco de seleccion (estilo Peek)
class Window {
public:
    using RecordCallback = std::function<void(OutputFormat format, int fps, int gif_fps)>;
    using StopCallback = std::function<void()>;
    using CancelCallback = std::function<void()>;
    using SaveCallback = std::function<void(const std::string& path)>;
    using DiscardCallback = std::function<void()>;

    explicit Window(GtkApplication* app);
    ~Window() = default;

    void set_state(AppState state);
    void update_timer(double seconds);
    void show_error(const std::string& message);
    void show_save_dialog(OutputFormat format);
    void present();

    // ocultar la ventana principal (antes de grabar)
    void hide();
    // restaurar la ventana principal
    void show_main();
    // mostrar barra flotante + borde alrededor de la region de captura
    void show_recording_bar(const CaptureRegion& region);

    // obtener la region de la ventana via hyprctl
    CaptureRegion get_capture_region() const;

    GtkWidget* widget() const { return GTK_WIDGET(window_); }

    RecordCallback on_record;
    StopCallback on_stop;
    CancelCallback on_cancel;
    SaveCallback on_save;
    DiscardCallback on_discard;

private:
    void build_ui();
    void apply_transparency();

    void build_recording_window();
    void create_border_windows();
    void show_border(const CaptureRegion& region);
    void hide_border();

    GtkApplication* app_ = nullptr;
    GtkWindow* window_ = nullptr;
    GtkWindow* recording_window_ = nullptr;  // barra flotante durante grabacion
    GtkWindow* border_windows_[4] = {};      // top, bottom, left, right
    GtkStack* stack_ = nullptr;
    GtkWidget* controls_box_ = nullptr;

    // controles idle
    GtkWidget* format_row_ = nullptr;
    GtkWidget* fps_row_ = nullptr;
    GtkWidget* gif_fps_row_ = nullptr;

    // controles recording
    GtkLabel* timer_label_ = nullptr;

    // controles converting
    GtkSpinner* converting_spinner_ = nullptr;

    AppState current_state_ = AppState::IDLE;
};

} // namespace week
