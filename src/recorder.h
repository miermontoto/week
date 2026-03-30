#pragma once

#include "window.h"
#include <gst/gst.h>
#include <functional>
#include <string>
#include <cstdint>

namespace week {

class Recorder {
public:
    using StoppedCallback = std::function<void(bool success, std::string temp_path)>;
    using TickCallback = std::function<void(double elapsed_seconds)>;

    // crop define la region a capturar dentro del monitor completo
    Recorder(int pw_fd, uint32_t node_id, int framerate,
             const std::string& temp_path, const CaptureRegion& crop);
    ~Recorder();

    bool start();
    void stop(StoppedCallback callback);

    void set_tick_callback(TickCallback callback);
    double elapsed_seconds() const;

private:
    static gboolean on_bus_message(GstBus* bus, GstMessage* msg, gpointer data);
    static gboolean on_tick(gpointer data);
    void handle_eos();
    void handle_error(GstMessage* msg);
    void cleanup_pipeline();

    int pw_fd_;
    uint32_t node_id_;
    int framerate_;
    std::string temp_path_;
    CaptureRegion crop_;

    GstElement* pipeline_ = nullptr;
    guint bus_watch_id_ = 0;
    guint tick_id_ = 0;
    guint eos_timeout_id_ = 0;

    StoppedCallback stopped_callback_;
    TickCallback tick_callback_;
    bool stopping_ = false;
};

} // namespace week
