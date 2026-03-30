#include "recorder.h"
#include "config.h"
#include <iostream>
#include <format>

namespace week {

Recorder::Recorder(int pw_fd, uint32_t node_id, int framerate,
                   const std::string& temp_path, const CaptureRegion& crop)
    : pw_fd_(pw_fd), node_id_(node_id), framerate_(framerate),
      temp_path_(temp_path), crop_(crop) {}

Recorder::~Recorder() {
    cleanup_pipeline();
}

bool Recorder::start() {
    // videocrop usa offsets desde cada borde, no coordenadas
    int crop_right = crop_.monitor_width - crop_.x - crop_.width;
    int crop_bottom = crop_.monitor_height - crop_.y - crop_.height;
    // clamp a 0 para evitar valores negativos
    if (crop_right < 0) crop_right = 0;
    if (crop_bottom < 0) crop_bottom = 0;
    int crop_left = crop_.x > 0 ? crop_.x : 0;
    int crop_top = crop_.y > 0 ? crop_.y : 0;

    std::cerr << std::format("crop: top={} left={} right={} bottom={} (monitor {}x{})",
        crop_top, crop_left, crop_right, crop_bottom,
        crop_.monitor_width, crop_.monitor_height) << std::endl;

    // pipeline: captura monitor completo, recorta a la region de la ventana
    // capsfilter fuerza formato raw para evitar problemas con DMA-BUF
    auto pipeline_str = std::format(
        "pipewiresrc fd={} path={} do-timestamp=true keepalive-time=1000 ! "
        "capsfilter caps=video/x-raw ! "
        "videoconvert ! "
        "videocrop top={} left={} right={} bottom={} ! "
        "videorate ! "
        "video/x-raw,framerate={}/1 ! "
        "queue ! "
        "openh264enc complexity=2 bitrate=4000000 ! "
        "matroskamux ! "
        "filesink location={}",
        pw_fd_, node_id_,
        crop_top, crop_left, crop_right, crop_bottom,
        framerate_,
        temp_path_
    );

    GError* error = nullptr;
    pipeline_ = gst_parse_launch(pipeline_str.c_str(), &error);
    if (error) {
        std::cerr << std::format("error al crear pipeline: {}", error->message) << std::endl;
        g_error_free(error);
        return false;
    }

    // watch en el bus para mensajes EOS y errores
    auto* bus = gst_pipeline_get_bus(GST_PIPELINE(pipeline_));
    bus_watch_id_ = gst_bus_add_watch(bus, on_bus_message, this);
    gst_object_unref(bus);

    // timer para actualizar la UI
    tick_id_ = g_timeout_add(TIMER_INTERVAL_MS, on_tick, this);

    auto ret = gst_element_set_state(pipeline_, GST_STATE_PLAYING);
    if (ret == GST_STATE_CHANGE_FAILURE) {
        std::cerr << "error al iniciar el pipeline" << std::endl;
        cleanup_pipeline();
        return false;
    }

    return true;
}

void Recorder::stop(StoppedCallback callback) {
    if (stopping_) return;
    stopping_ = true;
    stopped_callback_ = std::move(callback);

    gst_element_send_event(pipeline_, gst_event_new_eos());

    // timeout de seguridad
    eos_timeout_id_ = g_timeout_add(EOS_TIMEOUT_MS, [](gpointer data) -> gboolean {
        auto* self = static_cast<Recorder*>(data);
        std::cerr << "timeout esperando EOS, forzando parada" << std::endl;
        self->eos_timeout_id_ = 0;
        self->handle_eos();
        return G_SOURCE_REMOVE;
    }, this);
}

void Recorder::set_tick_callback(TickCallback callback) {
    tick_callback_ = std::move(callback);
}

double Recorder::elapsed_seconds() const {
    if (!pipeline_) return 0.0;
    gint64 position = 0;
    if (gst_element_query_position(pipeline_, GST_FORMAT_TIME, &position)) {
        return static_cast<double>(position) / GST_SECOND;
    }
    return 0.0;
}

gboolean Recorder::on_bus_message(GstBus*, GstMessage* msg, gpointer data) {
    auto* self = static_cast<Recorder*>(data);

    switch (GST_MESSAGE_TYPE(msg)) {
        case GST_MESSAGE_EOS:
            self->handle_eos();
            break;
        case GST_MESSAGE_ERROR:
            self->handle_error(msg);
            break;
        default:
            break;
    }
    return TRUE;
}

gboolean Recorder::on_tick(gpointer data) {
    auto* self = static_cast<Recorder*>(data);
    if (self->tick_callback_) {
        self->tick_callback_(self->elapsed_seconds());
    }
    return G_SOURCE_CONTINUE;
}

void Recorder::handle_eos() {
    if (eos_timeout_id_) {
        g_source_remove(eos_timeout_id_);
        eos_timeout_id_ = 0;
    }

    gst_element_set_state(pipeline_, GST_STATE_NULL);

    if (stopped_callback_) {
        auto cb = std::move(stopped_callback_);
        cb(true, temp_path_);
    }
}

void Recorder::handle_error(GstMessage* msg) {
    GError* error = nullptr;
    gchar* debug = nullptr;
    gst_message_parse_error(msg, &error, &debug);
    std::cerr << std::format("error en pipeline: {}", error->message) << std::endl;
    if (debug) {
        std::cerr << "debug: " << debug << std::endl;
        g_free(debug);
    }

    gst_element_set_state(pipeline_, GST_STATE_NULL);

    if (stopped_callback_) {
        auto cb = std::move(stopped_callback_);
        cb(false, "");
    }
    g_error_free(error);
}

void Recorder::cleanup_pipeline() {
    if (tick_id_) {
        g_source_remove(tick_id_);
        tick_id_ = 0;
    }
    if (eos_timeout_id_) {
        g_source_remove(eos_timeout_id_);
        eos_timeout_id_ = 0;
    }
    if (bus_watch_id_) {
        g_source_remove(bus_watch_id_);
        bus_watch_id_ = 0;
    }
    if (pipeline_) {
        gst_element_set_state(pipeline_, GST_STATE_NULL);
        gst_object_unref(pipeline_);
        pipeline_ = nullptr;
    }
}

} // namespace week
