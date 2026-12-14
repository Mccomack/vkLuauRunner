export module tree;

import std;

export namespace tree {
    // 기본값은 null(어떤 노드도 가리키지 않음)
    struct NodeId {
        static constexpr std::uint32_t kNullIndex =
            std::numeric_limits<std::uint32_t>::max();

        std::uint32_t index = kNullIndex;
        std::uint32_t generation = 0;

        bool isNull() const { return index == kNullIndex; }
        bool operator==(const NodeId&) const = default;
    };

    // 파괴된 id를 받는 연산은 std::invalid_argument. valid()만 던지지 않음
    template <class T>
    class Tree {
       public:
        // root는 부모를 가질 수 없고 roots()에 추가한 순서로 나열됨
        NodeId create(T value = {}, bool root = false) {
            std::uint32_t index;
            if (!free_.empty()) {
                index = free_.back();
                free_.pop_back();
            } else {
                if (slots_.size() >= NodeId::kNullIndex)
                    throw std::length_error("tree::Tree: too many nodes");
                index = static_cast<std::uint32_t>(slots_.size());
                slots_.emplace_back();
            }
            Slot& s = slots_[index];
            s.value = std::move(value);
            s.root = root;
            s.parent = NodeId{};
            s.children.clear();
            s.alive = true;
            alive_++;
            NodeId id{index, s.generation};
            if (root)
                roots_.push_back(id);
            return id;
        }

        // parent가 null이면 떼어냄
        void setParent(NodeId id, NodeId parent) {
            Slot& s = slot(id);
            if (!parent.isNull()) {
                slot(parent);
                if (s.root)
                    throw std::invalid_argument(
                        "tree::Tree: root cannot have a parent"
                    );
                for (NodeId p = parent; !p.isNull();
                     p = slots_[p.index].parent)
                    if (p == id)
                        throw std::invalid_argument("tree::Tree: cycle");
            }
            if (s.parent == parent)
                return;
            if (!s.parent.isNull())
                std::erase(slots_[s.parent.index].children, id);
            s.parent = parent;
            if (!parent.isNull())
                slots_[parent.index].children.push_back(id);
        }

        // 자손까지 파괴
        void destroy(NodeId id) {
            Slot& top = slot(id);
            if (!top.parent.isNull())
                std::erase(slots_[top.parent.index].children, id);
            if (top.root)
                std::erase(roots_, id);

            std::vector<NodeId> stack{id};
            while (!stack.empty()) {
                NodeId cur = stack.back();
                stack.pop_back();
                Slot& s = slots_[cur.index];
                stack.insert(stack.end(), s.children.begin(), s.children.end());
                s.children.clear();
                s.children.shrink_to_fit();
                s.value = T{};
                s.parent = NodeId{};
                s.alive = false;
                s.generation++;
                free_.push_back(cur.index);
                alive_--;
            }
        }

        bool valid(NodeId id) const {
            return id.index < slots_.size() && slots_[id.index].alive &&
                   slots_[id.index].generation == id.generation;
        }

        T& node(NodeId id) { return slot(id).value; }
        const T& node(NodeId id) const { return slot(id).value; }
        NodeId parent(NodeId id) const { return slot(id).parent; }
        // 추가한 순서
        std::span<const NodeId> children(NodeId id) const {
            return slot(id).children;
        }
        std::span<const NodeId> roots() const { return roots_; }
        std::size_t size() const { return alive_; }

       private:
        struct Slot {
            T value{};
            NodeId parent;
            std::vector<NodeId> children;
            std::uint32_t generation = 0;
            bool alive = false;
            bool root = false;
        };

        Slot& slot(NodeId id) {
            if (!valid(id))
                throw std::invalid_argument("tree::Tree: invalid node id");
            return slots_[id.index];
        }

        const Slot& slot(NodeId id) const {
            if (!valid(id))
                throw std::invalid_argument("tree::Tree: invalid node id");
            return slots_[id.index];
        }

        std::vector<Slot> slots_;
        std::vector<std::uint32_t> free_;
        std::vector<NodeId> roots_;
        std::size_t alive_ = 0;
    };
}
