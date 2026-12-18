#include "mtp_explorer/controller_browser.hpp"
#include "mtp_explorer/file_copy_service.hpp"
#include "mtp_explorer/mtp_wire_file_system_provider.hpp"
#include "mtp_explorer/posix_filesystem_provider.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

int main() {
    std::vector<std::string> names{"mtp", "ps5", "explorer"};
    std::sort(names.begin(), names.end());
    mtp_explorer::BrowserButtonBindings bindings{1u, 2u, 4u, 8u, 16u};
    mtp_explorer::BrowserAction action{};
    if (!mtp_explorer::map_browser_button_press(4u, 0u, bindings, action))
        return 1;
    std::unique_ptr<mtp_explorer::FileReader> reader;
    return names.size() == 3 && action == mtp_explorer::BrowserAction::Confirm ? 0 : 2;
}
