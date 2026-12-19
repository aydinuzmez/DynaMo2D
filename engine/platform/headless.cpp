#include "foundation/core.hpp"

#include <iostream>
#include <string_view>

#ifdef FOUNDATION_PROJECT_CLI
namespace foundation {
int project_cli(int argc, char** argv);
}
#endif

#ifdef FOUNDATION_MCP
#include <filesystem>
namespace foundation { int mcp_server(int argc, char** argv); }
#endif

int main(int argc, char** argv) {
#ifdef FOUNDATION_MCP
    if (argc >= 2 && std::string_view(argv[1]) == "mcp")
        return foundation::mcp_server(argc, argv);
#endif
#ifdef FOUNDATION_PROJECT_CLI
    if (argc > 1) {
        const std::string_view action(argv[1]);
#ifdef FOUNDATION_PYTHON
        if (action == "script") return foundation::project_cli(argc, argv);
#endif
        if (action == "new" || action == "inspect" || action == "validate" || action == "edit" || action == "save-as" || action == "refresh-rig" || action == "sample-animation" || action == "export-runtime") {
            return foundation::project_cli(argc, argv);
        }
    }
#endif
    if (argc > 2 || (argc == 2 && std::string_view(argv[1]) != "--version")) {
        std::cerr << "Usage: foundation_headless [--version]\n";
#ifdef FOUNDATION_PROJECT_CLI
        std::cerr << "       foundation_headless {new|inspect|validate|edit|save-as|refresh-rig} PROJECT [NAME|DESTINATION|CHARACTER_ID]\n";
        std::cerr << "       foundation_headless sample-animation PROJECT CLIP_ID TICK [CHARACTER_ID]\n";
#ifdef FOUNDATION_PYTHON
        std::cerr << "       foundation_headless script PROJECT SCRIPT --dry-run|--apply (trusted scripts execute in both modes)\n";
#endif
        std::cerr << "       foundation_headless export-runtime PROJECT RIG_ID {json|binary} ATLAS_RELATIVE_PATH\n";
#endif
        return 2;
    }

    const auto info = foundation::build_info();
    std::cout << "DynaMo2D " << info.version << " (" << info.configuration << ", "
              << foundation::platform_name(foundation::platform()) << ", " << info.compiler << ")\n";
    if (argc == 2) {
        return 0;
    }

    foundation::Engine engine([](foundation::LogRecord record) {
        std::clog << "level=" << (record.level == foundation::Level::info ? "info" : "error")
                  << " event=" << record.event << " message=\"" << record.message << "\"\n";
    });
    if (engine.start() != foundation::StartResult::started) {
        return 1;
    }
    engine.stop();
    return 0;
}
