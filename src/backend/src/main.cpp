#include "appload_client.h"
#include "bible_backend.h"

#include <iostream>
#include <memory>

// AppLoad startet dieses Binary mit argv[1] = Pfad eines temporären Unix
// Sockets (SOCK_SEQPACKET). Siehe README.MD von https://github.com/asivery/rm-appload.
int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: " << argv[0] << " <appload unix socket path>" << std::endl;
        return 2;
    }

    appload::AppLoad app(std::make_unique<bible::BibleBackend>(), argv[1]);
    return app.run();
}
