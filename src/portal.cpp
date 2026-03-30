#include "portal.h"
#include <gio/gunixfdlist.h>
#include <iostream>
#include <format>

namespace week {

Portal::Portal() {
    GError* error = nullptr;
    connection_ = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    if (error) {
        std::cerr << "error al conectar al session bus: " << error->message << std::endl;
        g_error_free(error);
        return;
    }

    // extraer el sender name y convertir para predecir request paths
    const char* unique = g_dbus_connection_get_unique_name(connection_);
    if (unique) {
        sender_name_ = unique + 1; // quitar el ':'
        for (auto& c : sender_name_) {
            if (c == '.') c = '_';
        }
    }
}

Portal::~Portal() {
    close_session();
    if (connection_) {
        g_object_unref(connection_);
    }
}

std::string Portal::predict_request_path(const std::string& token) {
    return std::format("/org/freedesktop/portal/desktop/request/{}/{}", sender_name_, token);
}

void Portal::start_session(ReadyCallback callback) {
    callback_ = std::move(callback);
    if (!connection_) {
        finish(false, "no hay conexion D-Bus");
        return;
    }
    create_session();
}

void Portal::create_session() {
    auto token = std::format("week_{}", counter_);
    auto session_token = std::format("week_session_{}", counter_);
    counter_++;

    auto request_path = predict_request_path(token);

    // suscribirse a la respuesta antes de llamar
    signal_sub_id_ = g_dbus_connection_signal_subscribe(
        connection_, BUS_NAME, REQUEST_IFACE, "Response",
        request_path.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NO_MATCH_RULE,
        on_create_session_response, this, nullptr
    );

    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token.c_str()));
    g_variant_builder_add(&options, "{sv}", "session_handle_token", g_variant_new_string(session_token.c_str()));

    g_dbus_connection_call(
        connection_, BUS_NAME, OBJECT_PATH, SCREENCAST_IFACE,
        "CreateSession",
        g_variant_new("(a{sv})", &options),
        G_VARIANT_TYPE("(o)"),
        G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr, nullptr
    );
}

void Portal::on_create_session_response(GDBusConnection* conn, const gchar*,
    const gchar*, const gchar*, const gchar*,
    GVariant* params, gpointer user_data) {

    auto* self = static_cast<Portal*>(user_data);
    g_dbus_connection_signal_unsubscribe(self->connection_, self->signal_sub_id_);

    guint32 response;
    GVariant* results = nullptr;
    g_variant_get(params, "(u@a{sv})", &response, &results);

    if (response != 0) {
        if (results) g_variant_unref(results);
        self->finish(false, "usuario cancelo la creacion de sesion");
        return;
    }

    GVariant* handle = g_variant_lookup_value(results, "session_handle", G_VARIANT_TYPE_STRING);
    if (handle) {
        self->session_handle_ = g_variant_get_string(handle, nullptr);
        g_variant_unref(handle);
    }
    g_variant_unref(results);

    self->select_sources();
}

void Portal::select_sources() {
    auto token = std::format("week_{}", counter_);
    counter_++;

    auto request_path = predict_request_path(token);

    signal_sub_id_ = g_dbus_connection_signal_subscribe(
        connection_, BUS_NAME, REQUEST_IFACE, "Response",
        request_path.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NO_MATCH_RULE,
        on_select_sources_response, this, nullptr
    );

    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token.c_str()));
    // tipo 3 = MONITOR | WINDOW
    g_variant_builder_add(&options, "{sv}", "types", g_variant_new_uint32(3));
    g_variant_builder_add(&options, "{sv}", "multiple", g_variant_new_boolean(FALSE));
    // cursor_mode 2 = EMBEDDED (cursor dibujado en el stream)
    g_variant_builder_add(&options, "{sv}", "cursor_mode", g_variant_new_uint32(2));

    g_dbus_connection_call(
        connection_, BUS_NAME, OBJECT_PATH, SCREENCAST_IFACE,
        "SelectSources",
        g_variant_new("(oa{sv})", session_handle_.c_str(), &options),
        G_VARIANT_TYPE("(o)"),
        G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr, nullptr
    );
}

void Portal::on_select_sources_response(GDBusConnection* conn, const gchar*,
    const gchar*, const gchar*, const gchar*,
    GVariant* params, gpointer user_data) {

    auto* self = static_cast<Portal*>(user_data);
    g_dbus_connection_signal_unsubscribe(self->connection_, self->signal_sub_id_);

    guint32 response;
    GVariant* results = nullptr;
    g_variant_get(params, "(u@a{sv})", &response, &results);
    if (results) g_variant_unref(results);

    if (response != 0) {
        self->finish(false, "usuario cancelo la seleccion de fuente");
        return;
    }

    self->start_portal();
}

void Portal::start_portal() {
    auto token = std::format("week_{}", counter_);
    counter_++;

    auto request_path = predict_request_path(token);

    signal_sub_id_ = g_dbus_connection_signal_subscribe(
        connection_, BUS_NAME, REQUEST_IFACE, "Response",
        request_path.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NO_MATCH_RULE,
        on_start_response, this, nullptr
    );

    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token.c_str()));

    // parent_window vacio en wayland
    g_dbus_connection_call(
        connection_, BUS_NAME, OBJECT_PATH, SCREENCAST_IFACE,
        "Start",
        g_variant_new("(osa{sv})", session_handle_.c_str(), "", &options),
        G_VARIANT_TYPE("(o)"),
        G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr, nullptr
    );
}

void Portal::on_start_response(GDBusConnection* conn, const gchar*,
    const gchar*, const gchar*, const gchar*,
    GVariant* params, gpointer user_data) {

    auto* self = static_cast<Portal*>(user_data);
    g_dbus_connection_signal_unsubscribe(self->connection_, self->signal_sub_id_);

    guint32 response;
    GVariant* results = nullptr;
    g_variant_get(params, "(u@a{sv})", &response, &results);

    if (response != 0) {
        if (results) g_variant_unref(results);
        self->finish(false, "usuario cancelo la seleccion de pantalla");
        return;
    }

    // extraer streams: a(ua{sv})
    GVariant* streams = g_variant_lookup_value(results, "streams", G_VARIANT_TYPE("a(ua{sv})"));
    if (!streams || g_variant_n_children(streams) == 0) {
        if (streams) g_variant_unref(streams);
        g_variant_unref(results);
        self->finish(false, "no se recibieron streams del portal");
        return;
    }

    GVariant* first_stream = g_variant_get_child_value(streams, 0);
    GVariant* node_id_variant = g_variant_get_child_value(first_stream, 0);
    self->result_.node_id = g_variant_get_uint32(node_id_variant);

    g_variant_unref(node_id_variant);
    g_variant_unref(first_stream);
    g_variant_unref(streams);
    g_variant_unref(results);

    self->open_pipewire_remote();
}

void Portal::open_pipewire_remote() {
    GError* error = nullptr;
    GUnixFDList* fd_list = nullptr;

    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE("a{sv}"));

    GVariant* result = g_dbus_connection_call_with_unix_fd_list_sync(
        connection_, BUS_NAME, OBJECT_PATH, SCREENCAST_IFACE,
        "OpenPipeWireRemote",
        g_variant_new("(oa{sv})", session_handle_.c_str(), &options),
        G_VARIANT_TYPE("(h)"),
        G_DBUS_CALL_FLAGS_NONE, -1,
        nullptr, &fd_list, nullptr, &error
    );

    if (error) {
        std::string msg = std::format("error al abrir PipeWire remote: {}", error->message);
        g_error_free(error);
        finish(false, msg);
        return;
    }

    gint32 fd_index;
    g_variant_get(result, "(h)", &fd_index);
    g_variant_unref(result);

    result_.pw_fd = g_unix_fd_list_get(fd_list, fd_index, &error);
    g_object_unref(fd_list);

    if (error) {
        std::string msg = std::format("error al obtener fd: {}", error->message);
        g_error_free(error);
        finish(false, msg);
        return;
    }

    finish(true);
}

void Portal::close_session() {
    if (!session_handle_.empty() && connection_) {
        g_dbus_connection_call(
            connection_, BUS_NAME, session_handle_.c_str(),
            "org.freedesktop.portal.Session", "Close",
            g_variant_new("()"), nullptr,
            G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr, nullptr
        );
        session_handle_.clear();
    }
}

void Portal::finish(bool success, std::string error) {
    if (callback_) {
        auto cb = std::move(callback_);
        cb(success, result_, std::move(error));
    }
}

} // namespace week
