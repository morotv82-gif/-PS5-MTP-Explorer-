#include <cstddef>
#include <cstring>

namespace {

struct NotificationRequest {
    char useless1[45];
    char message[3075];
};

constexpr char kStartupMessage[] =
    "PS5 MTP Explorer diagnostic payload loaded. USB/MTP is not initialized yet.";

}  // namespace

extern "C" int sceKernelSendNotificationRequest(
    int,
    NotificationRequest*,
    std::size_t,
    int);

int main() {
    NotificationRequest request{};
    std::strncpy(request.message, kStartupMessage, sizeof(request.message) - 1);
    return sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}
