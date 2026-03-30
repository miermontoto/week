#pragma once

#include "config.h"
#include "portal.h"
#include "recorder.h"
#include "converter.h"
#include "window.h"
#include <memory>
#include <string>

namespace week {

class Application {
public:
    Application();
    ~Application();

    int run(int argc, char* argv[]);

private:
    void on_activate(GtkApplication* app);
    void start_recording(OutputFormat format, int fps, int gif_fps);
    void stop_recording();
    void cancel_current();
    void on_portal_ready(bool success, PortalResult result, std::string error);
    void on_recording_stopped(bool success, std::string temp_path);
    void on_conversion_done(bool success, std::string error);
    void on_save(const std::string& dest_path);
    void on_discard();
    void reset_to_idle();

    std::string create_temp_dir();

    GtkApplication* app_ = nullptr;
    std::unique_ptr<Window> window_;
    std::unique_ptr<Portal> portal_;
    std::unique_ptr<Recorder> recorder_;
    std::unique_ptr<Converter> converter_;

    AppState state_ = AppState::IDLE;
    OutputFormat current_format_ = OutputFormat::GIF;
    int current_fps_ = DEFAULT_FPS;
    int current_gif_fps_ = DEFAULT_GIF_FPS;
    CaptureRegion capture_region_;
    std::string temp_dir_;
    std::string temp_recording_path_;
    std::string temp_output_path_;
};

} // namespace week
