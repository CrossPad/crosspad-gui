// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>

#include "crosspad-gui/components/markdown_view.h"
#include "gui_test_platform.h"

#include <string>
#include <vector>

using namespace crosspad_gui;

namespace {

void collect(lv_obj_t* obj, std::vector<std::string>& out)
{
    if (lv_obj_check_type(obj, &lv_label_class)) out.push_back(lv_label_get_text(obj));
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) collect(lv_obj_get_child(obj, i), out);
}

} // namespace

TEST_CASE("Markdown: an HTML comment is not text", "[markdown]")
{
    guitest::GuiFixture f;
    markdown_render(f.screen,
                    "<!-- kit: sampler -->\n"
                    "## Kits\n"
                    "- Kits live on the card. <!-- kit: sampler -->\n"
                    "Plain <!-- a --> text\n");
    f.advance(1);

    std::vector<std::string> shown;
    collect(f.screen, shown);
    std::string all;
    for (const std::string& s : shown) {
        CHECK(s.find("<!--") == std::string::npos);
        all += s + "|";
    }
    CHECK(all.find("Kits live on the card.|") != std::string::npos);
    CHECK(all.find("Plain  text") != std::string::npos);
}
