#pragma once

#include "graph.hpp"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tree {

template <typename Tnode_data, typename Tedge_data,
          typename = std::enable_if_t<graph::detail::is_valid_data_v<Tnode_data> &&
                                      graph::detail::is_valid_data_v<Tedge_data>>>
class tree_t : public graph::orgraph_t<Tnode_data, Tedge_data> {
    using base = graph::orgraph_t<Tnode_data, Tedge_data>;

public:
    using node_t = typename base::node_t;
    using edge_t = typename base::edge_t;
    using node_iterator = typename base::node_iterator;
    using node_const_iterator = typename base::node_const_iterator;
    using edge_iterator = typename base::edge_iterator;

    tree_t() = default;

    // 1.4.1. Геттер корня дерева
    std::optional<node_iterator> root() const noexcept { return root_; }

    bool has_root() const noexcept { return root_.has_value(); }

    template <typename... Args>
    node_iterator create_node(Args&&... args) {
        auto result = base::create_node(std::forward<Args>(args)...);
        if (!root_) {
            root_ = result;
        }
        return result;
    }

    void set_root(node_iterator new_root) {
        GRAPH_DEBUG_CHECK(this->owns(new_root));
        root_ = new_root;
    }

    template <typename... Args>
    node_iterator add_child(node_iterator parent, Args&&... args) {
        GRAPH_DEBUG_CHECK(this->owns(parent));
        auto child = base::create_node(std::forward<Args>(args)...);
        if (!root_) {
            root_ = child;
        }
        base::create_edge(parent, child);
        GRAPH_DEBUG_CHECK(check());
        return child;
    }

    void remove_node(node_iterator node) {
        GRAPH_DEBUG_CHECK(this->owns(node));

        std::vector<node_iterator> subtree;
        collect_subtree(node, subtree);

        if (root_ && *root_ == node) {
            root_.reset();
        }
        for (auto it = subtree.rbegin(); it != subtree.rend(); ++it) {
            base::remove_node(*it);
        }
        GRAPH_DEBUG_CHECK(check());
    }

    // 1.4.2. Проверка корректности: структура графа + свойства дерева.
    bool check() const override {
        if (!base::check_structure()) {
            return false;
        }

        // Пока корень не задан, дерево находится в стадии построения.
        if (!root_) {
            return true;
        }
        if (!this->owns(*root_)) {
            return false;
        }

        const node_t* root_node = &**root_;

        std::unordered_map<const node_t*, std::size_t> indegree;
        for (const auto& node : this->nodes_) {
            indegree[&node] = 0;
        }
        for (const auto& edge : this->edges_) {
            ++indegree[&*edge.succ()];
        }
        if (indegree[root_node] != 0) {
            return false;
        }
        for (const auto& node : this->nodes_) {
            if (&node != root_node && indegree[&node] != 1) {
                return false;
            }
        }

        // Отсутствие циклов: алгоритм Кана.
        std::unordered_map<const node_t*, std::size_t> remaining = indegree;
        std::vector<const node_t*> queue;
        for (const auto& [node, degree] : remaining) {
            if (degree == 0) {
                queue.push_back(node);
            }
        }
        std::size_t processed = 0;
        while (!queue.empty()) {
            const node_t* current = queue.back();
            queue.pop_back();
            ++processed;
            for (auto edge_it : current->out_edges()) {
                const node_t* child = &*edge_it->succ();
                if (--remaining[child] == 0) {
                    queue.push_back(child);
                }
            }
        }
        if (processed != this->nodes_.size()) {
            return false;
        }

        // Все узлы достижимы из корня.
        std::unordered_set<const node_t*> visited;
        std::vector<const node_t*> stack{root_node};
        visited.insert(root_node);
        while (!stack.empty()) {
            const node_t* current = stack.back();
            stack.pop_back();
            for (auto edge_it : current->out_edges()) {
                const node_t* child = &*edge_it->succ();
                if (visited.insert(child).second) {
                    stack.push_back(child);
                }
            }
        }
        return visited.size() == this->nodes_.size();
    }

private:
    void collect_subtree(node_iterator node, std::vector<node_iterator>& result) const {
        if (std::find(result.begin(), result.end(), node) != result.end()) {
            return;
        }
        result.push_back(node);
        for (auto edge_it : node->out_edges()) {
            collect_subtree(edge_it->succ(), result);
        }
    }

    std::optional<node_iterator> root_;
};

} // tree
