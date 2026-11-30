module;
#include <glm/glm.hpp>

export module graphic:drawBatch;

import std;

import vulkan;

export namespace graphic::text {
    // 그리기 상태가 같은 연속 쿼드
    struct Batch {
        std::uint32_t firstQuad = 0;
        std::uint32_t quadCount = 0;
        // x, y, 폭, 높이(px). 없으면 화면 전체
        std::optional<glm::vec4> clip;
        // 0은 이미지 없음(흰 텍스처)
        std::uint32_t image = 0;

        bool operator==(const Batch&) const = default;
    };

    class BatchList {
       public:
        // 이후 쌓이는 쿼드에 적용. quadCount는 지금까지 쌓인 쿼드 수
        void setClip(std::uint32_t quadCount, std::optional<glm::vec4> clip);
        void setImage(std::uint32_t quadCount, std::uint32_t image);
        // 빈 묶음은 뺌
        std::vector<Batch> finish(std::uint32_t quadCount) const;
        void clear() { marks.clear(); }

       private:
        std::vector<Batch> marks;

        Batch current() const;
        void push(Batch mark);
    };

    // 반올림하고 화면 안으로 자름. NaN은 0
    vk::Rect2D toScissor(std::optional<glm::vec4> clip, vk::Extent2D extent);
}

graphic::text::Batch graphic::text::BatchList::current() const {
    return marks.empty() ? Batch{} : marks.back();
}

void graphic::text::BatchList::push(Batch mark) {
    if (!marks.empty() && marks.back().firstQuad == mark.firstQuad) {
        marks.back() = mark;
        return;
    }
    Batch cur = current();
    if (cur.clip == mark.clip && cur.image == mark.image)
        return;
    marks.push_back(mark);
}

void graphic::text::BatchList::setClip(
    std::uint32_t quadCount,
    std::optional<glm::vec4> clip
) {
    Batch mark = current();
    mark.firstQuad = quadCount;
    mark.clip = clip;
    push(mark);
}

void graphic::text::BatchList::setImage(
    std::uint32_t quadCount,
    std::uint32_t image
) {
    Batch mark = current();
    mark.firstQuad = quadCount;
    mark.image = image;
    push(mark);
}

std::vector<graphic::text::Batch> graphic::text::BatchList::finish(
    std::uint32_t quadCount
) const {
    std::vector<Batch> out;
    std::vector<Batch> all;
    if (marks.empty() || marks.front().firstQuad > 0)
        all.push_back(Batch{});
    all.insert(all.end(), marks.begin(), marks.end());

    for (std::size_t i = 0; i < all.size(); i++) {
        std::uint32_t first = std::min(all[i].firstQuad, quadCount);
        std::uint32_t end = i + 1 < all.size()
                                ? std::min(all[i + 1].firstQuad, quadCount)
                                : quadCount;
        if (end <= first)
            continue;
        if (!out.empty() && out.back().clip == all[i].clip &&
            out.back().image == all[i].image) {
            out.back().quadCount += end - first;
            continue;
        }
        Batch b = all[i];
        b.firstQuad = first;
        b.quadCount = end - first;
        out.push_back(b);
    }
    return out;
}

vk::Rect2D graphic::text::toScissor(
    std::optional<glm::vec4> clip,
    vk::Extent2D extent
) {
    if (!clip)
        return vk::Rect2D{.offset = {0, 0}, .extent = extent};

    auto edge = [](float v, std::uint32_t limit) -> std::int32_t {
        float r = std::round(v);
        if (!(r > 0.0f))
            return 0;
        return static_cast<std::int32_t>(
            std::min(r, static_cast<float>(limit))
        );
    };
    std::int32_t x0 = edge(clip->x, extent.width);
    std::int32_t y0 = edge(clip->y, extent.height);
    std::int32_t x1 = std::max(x0, edge(clip->x + clip->z, extent.width));
    std::int32_t y1 = std::max(y0, edge(clip->y + clip->w, extent.height));
    return vk::Rect2D{
        .offset = {x0, y0},
        .extent = {
            static_cast<std::uint32_t>(x1 - x0),
            static_cast<std::uint32_t>(y1 - y0)
        },
    };
}
