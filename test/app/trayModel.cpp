#include <gtest/gtest.h>
import std;
import luau;
import menumodel;

namespace {
    struct FailingTray : luau::object::TrayBackend {
        bool fail = false;
        std::vector<int> updates;

        void setTooltip(const std::string&) override {}
        void setMenu(const menu::Menu&) override {
            if (fail)
                throw std::runtime_error("tray entry failed");
        }
        void clearMenu() override {}
        void updateItem(int tag, const menu::Item&) override {
            updates.push_back(tag);
        }
        void destroy() override {}
    };

    menu::Item check(std::string id) {
        menu::Item i;
        i.kind = menu::Kind::Check;
        i.id = id;
        i.title = id;
        return i;
    }
}

TEST(TrayModel, FailedSetMenuLeavesNoStaleModel) {
    FailingTray backend;
    luau::object::Tray tray(backend);
    tray.setMenu({check("old")});

    backend.fail = true;
    EXPECT_THROW(tray.setMenu({check("new")}), std::runtime_error);

    tray.notifyMenuTag(1);
    EXPECT_TRUE(backend.updates.empty());
    EXPECT_THROW(
        tray.updateMenuItem("old", std::nullopt, false, std::nullopt),
        std::invalid_argument
    );
}
