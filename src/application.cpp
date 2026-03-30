#include "application.h"
#include <gst/gst.h>
#include <filesystem>
#include <iostream>
#include <format>
#include <unistd.h>

namespace fs = std::filesystem;

namespace week {

Application::Application() {
    app_ = gtk_application_new(APP_ID, G_APPLICATION_DEFAULT_FLAGS);

    g_signal_connect(app_, "activate", G_CALLBACK(+[](GtkApplication* app, gpointer data) {
        static_cast<Application*>(data)->on_activate(app);
    }), this);
}

Application::~Application() {
    if (app_) {
        g_object_unref(app_);
    }
    // limpiar directorio temporal
    if (!temp_dir_.empty() && fs::exists(temp_dir_)) {
        std::error_code ec;
        fs::remove_all(temp_dir_, ec);
    }
}

int Application::run(int argc, char* argv[]) {
    return g_application_run(G_APPLICATION(app_), argc, argv);
}

void Application::on_activate(GtkApplication* app) {
    // si la ventana ya existe, solo presentarla
    if (window_) {
        window_->present();
        return;
    }

    window_ = std::make_unique<Window>(app);

    window_->on_record = [this](OutputFormat fmt, int fps, int gif_fps) {
        start_recording(fmt, fps, gif_fps);
    };
    window_->on_stop = [this]() { stop_recording(); };
    window_->on_cancel = [this]() { cancel_current(); };
    window_->on_save = [this](const std::string& path) { on_save(path); };
    window_->on_discard = [this]() { on_discard(); };

    window_->present();
}

void Application::start_recording(OutputFormat format, int fps, int gif_fps) {
    if (state_ != AppState::IDLE) return;

    current_format_ = format;
    current_fps_ = fps;
    current_gif_fps_ = gif_fps;

    // capturar la region ANTES de ocultar la ventana o abrir el portal
    capture_region_ = window_->get_capture_region();
    std::cout << std::format("capturando region: {}x{} en ({}, {}) monitor: {}x{}",
        capture_region_.width, capture_region_.height,
        capture_region_.x, capture_region_.y,
        capture_region_.monitor_width, capture_region_.monitor_height) << std::endl;

    // ocultar la ventana principal para que no aparezca en la grabacion
    window_->hide();

    state_ = AppState::PORTAL_SELECTING;

    portal_ = std::make_unique<Portal>();
    portal_->start_session([this](bool success, PortalResult result, std::string error) {
        on_portal_ready(success, result, std::move(error));
    });
}

void Application::on_portal_ready(bool success, PortalResult result, std::string error) {
    if (!success) {
        std::cerr << "portal error: " << error << std::endl;
        window_->show_main();
        if (!error.empty()) {
            window_->show_error(error);
        }
        reset_to_idle();
        return;
    }

    // crear directorio temporal para la grabacion
    temp_dir_ = create_temp_dir();
    temp_recording_path_ = temp_dir_ + "/recording.mkv";
    temp_output_path_ = temp_dir_ + "/output" + format_extension(current_format_);

    recorder_ = std::make_unique<Recorder>(result.pw_fd, result.node_id, current_fps_,
                                           temp_recording_path_, capture_region_);
    recorder_->set_tick_callback([this](double secs) {
        window_->update_timer(secs);
    });

    if (!recorder_->start()) {
        window_->show_main();
        window_->show_error("Error starting recorder");
        reset_to_idle();
        return;
    }

    state_ = AppState::RECORDING;
    // mostrar barra flotante + borde alrededor de la region
    window_->show_recording_bar(capture_region_);
}

void Application::stop_recording() {
    if (state_ != AppState::RECORDING) return;

    state_ = AppState::STOPPING;
    window_->set_state(state_);

    recorder_->stop([this](bool success, std::string temp_path) {
        on_recording_stopped(success, std::move(temp_path));
    });
}

void Application::on_recording_stopped(bool success, std::string temp_path) {
    // cerrar la sesion del portal
    if (portal_) {
        portal_->close_session();
    }

    if (!success) {
        window_->show_error("Recording failed");
        reset_to_idle();
        return;
    }

    state_ = AppState::CONVERTING;
    window_->set_state(state_);

    converter_ = std::make_unique<Converter>(
        temp_recording_path_, temp_output_path_, current_format_, current_gif_fps_
    );
    converter_->run([this](bool ok, std::string error) {
        on_conversion_done(ok, std::move(error));
    });
}

void Application::on_conversion_done(bool success, std::string error) {
    if (!success) {
        std::cerr << "conversion error: " << error << std::endl;
        window_->show_error("Conversion failed");
        reset_to_idle();
        return;
    }

    state_ = AppState::DONE;
    window_->set_state(state_);
    window_->show_save_dialog(current_format_);
}

void Application::on_save(const std::string& dest_path) {
    if (dest_path.empty()) {
        on_discard();
        return;
    }

    std::error_code ec;
    fs::copy_file(temp_output_path_, dest_path, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        window_->show_error(std::format("Error saving: {}", ec.message()));
    }

    reset_to_idle();
}

void Application::on_discard() {
    reset_to_idle();
}

void Application::cancel_current() {
    switch (state_) {
        case AppState::PORTAL_SELECTING:
            if (portal_) portal_->close_session();
            break;
        case AppState::CONVERTING:
            if (converter_) converter_->cancel();
            break;
        default:
            break;
    }
    reset_to_idle();
}

void Application::reset_to_idle() {
    recorder_.reset();
    converter_.reset();
    portal_.reset();

    // limpiar temporales
    if (!temp_dir_.empty() && fs::exists(temp_dir_)) {
        std::error_code ec;
        fs::remove_all(temp_dir_, ec);
        temp_dir_.clear();
    }

    state_ = AppState::IDLE;
    window_->show_main();
    window_->set_state(state_);
}

std::string Application::create_temp_dir() {
    auto base = fs::temp_directory_path() / "week-XXXXXX";
    auto path = base.string();
    // mkdtemp modifica el string in-place
    if (!mkdtemp(path.data())) {
        std::cerr << "error al crear directorio temporal" << std::endl;
        return "/tmp/week-fallback";
    }
    return path;
}

} // namespace week
