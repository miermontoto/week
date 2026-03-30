#pragma once

#include <gio/gio.h>
#include <functional>
#include <string>
#include <cstdint>

namespace week {

// resultado del portal: fd de pipewire y node_id del stream
struct PortalResult {
    int pw_fd = -1;
    uint32_t node_id = 0;
};

// interactua con org.freedesktop.portal.ScreenCast via D-Bus
class Portal {
public:
    using ReadyCallback = std::function<void(bool success, PortalResult result, std::string error)>;

    Portal();
    ~Portal();

    // inicia la secuencia completa del portal: CreateSession -> SelectSources -> Start -> OpenPipeWireRemote
    void start_session(ReadyCallback callback);

    // cierra la sesion del portal
    void close_session();

private:
    static constexpr const char* BUS_NAME = "org.freedesktop.portal.Desktop";
    static constexpr const char* OBJECT_PATH = "/org/freedesktop/portal/desktop";
    static constexpr const char* SCREENCAST_IFACE = "org.freedesktop.portal.ScreenCast";
    static constexpr const char* REQUEST_IFACE = "org.freedesktop.portal.Request";

    void create_session();
    void select_sources();
    void start_portal();
    void open_pipewire_remote();

    // calcula el path del request para suscribirse antes de la llamada
    std::string predict_request_path(const std::string& token);

    // maneja la respuesta de cada paso
    static void on_create_session_response(GDBusConnection* conn, const gchar* sender,
        const gchar* path, const gchar* iface, const gchar* signal,
        GVariant* params, gpointer user_data);
    static void on_select_sources_response(GDBusConnection* conn, const gchar* sender,
        const gchar* path, const gchar* iface, const gchar* signal,
        GVariant* params, gpointer user_data);
    static void on_start_response(GDBusConnection* conn, const gchar* sender,
        const gchar* path, const gchar* iface, const gchar* signal,
        GVariant* params, gpointer user_data);

    void finish(bool success, std::string error = "");

    GDBusConnection* connection_ = nullptr;
    std::string sender_name_;
    std::string session_handle_;
    PortalResult result_;
    ReadyCallback callback_;
    int counter_ = 0;
    guint signal_sub_id_ = 0;
};

} // namespace week
