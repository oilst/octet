#include "standalone/StopSignals.h"
#include <csignal>
#include <utility>

namespace octet {
namespace {

constexpr int kSignals[] = {SIGTERM, SIGINT, SIGHUP};

} // namespace

StopSignals::StopSignals(std::function<void()> onStop) : onStop_(std::move(onStop)) {
    for (const int number : kSignals) {
        std::signal(number, SIG_IGN); // the source gets it also then
        dispatch_source_t source = dispatch_source_create(
            DISPATCH_SOURCE_TYPE_SIGNAL, static_cast<uintptr_t>(number), 0, dispatch_get_main_queue());
        dispatch_set_context(source, this);
        dispatch_source_set_event_handler_f(source,
                                            [](void* self) { static_cast<StopSignals*>(self)->onStop_(); });
        dispatch_resume(source);
        sources_.push_back(source);
    }
}

/// The message thread calls it, so no handler runs at the same time or later. The signals stay ignored,
/// because the program ends already, and a second signal must not interrupt that.
StopSignals::~StopSignals() {
    for (dispatch_source_t source : sources_) {
        dispatch_source_cancel(source);
        dispatch_release(source);
    }
}

} // namespace octet
