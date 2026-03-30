#include "application.h"
#include <gst/gst.h>
#include <adwaita.h>

int main(int argc, char* argv[]) {
    gst_init(&argc, &argv);
    adw_init();

    week::Application app;
    return app.run(argc, argv);
}
