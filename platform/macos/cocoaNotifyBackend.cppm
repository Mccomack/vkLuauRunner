module;
#include "cocoaNotify.h"

export module cocoaNotifyBackend;
import notify;

import std;

export class CocoaNotifyBackend : public notify::Backend {
    int nextId = 1;

    static void onEvent(int id, int kind) {
        notify::postEvent(
            id,
            kind == VK_COCOA_NOTIFY_CLICKED ? notify::EventKind::Clicked
                                            : notify::EventKind::Closed
        );
    }

   public:
    CocoaNotifyBackend() { vkCocoaNotifyInit(&CocoaNotifyBackend::onEvent); }

    bool supported() const override { return true; }

    int show(const notify::Notice& n) override {
        int id = nextId++;
        if (vkCocoaNotifyShow(
                id,
                n.title.c_str(),
                n.subtitle.c_str(),
                n.body.c_str(),
                n.silent
            ) != 0)
            throw std::runtime_error("cannot show the notification");
        return id;
    }

    void close(int id) override { vkCocoaNotifyClose(id); }
};
