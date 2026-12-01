#pragma once

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <functional>
#include <iterator>
#include <list>
#include <ostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace graph {

namespace detail {

// проверка условия того, что тип void или удовлетворяет 2 условиям копирования и присваивания.
template <typename T>
inline constexpr bool is_valid_data_v =
    std::is_void_v<T> || (std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>);

// хранилище данных узла/дуги
template <typename T, bool = std::is_void_v<T>>
class data_storage;

template <typename T>
class data_storage<T, false> {
private:
    T value_;

public:
    using data_type = T;

    template <typename... Args>
    explicit data_storage(Args&&... args) : value_(std::forward<Args>(args)...) {}

    T& data() noexcept { return value_; }
    const T& data() const noexcept { return value_; }
};

template <typename T>
class data_storage<T, true> {
public:
    using data_type = void;

    template <typename... Args>
    explicit data_storage(Args&&...) noexcept {}
};

[[noreturn]] void check_failed(const char* condition, const char* file, int line);

// получение подписи узла/дуги для DOT
template <typename Writer, typename Storage>
std::string make_label(Writer&& writer, const Storage& storage) {
    using data_type = typename Storage::data_type;
    if constexpr (std::is_void_v<data_type>) {
        if constexpr (std::is_invocable_v<Writer>) {
            return std::invoke(std::forward<Writer>(writer));
        } else {
            return {};
        }
    } else {
        if constexpr (std::is_invocable_v<Writer, const data_type&>) {
            return std::invoke(std::forward<Writer>(writer), storage.data());
        } else {
            return {};
        }
    }
}

std::string escape_dot(std::string value);

}

#ifdef DEBUG
#define GRAPH_DEBUG_CHECK(condition)                                                  \
    do {                                                                              \
        if (!(condition)) {                                                           \
            ::graph::detail::check_failed(#condition, __FILE__, __LINE__);            \
        }                                                                             \
    } while (false)
#else
#define GRAPH_DEBUG_CHECK(condition) do { (void)sizeof(bool(condition)); } while (false)
#endif

// сам ориентированный граф
template <typename Tnode_data, typename Tedge_data,
          typename = std::enable_if_t<detail::is_valid_data_v<Tnode_data> &&
                                      detail::is_valid_data_v<Tedge_data>>>
class orgraph_t {
public:
    class node_t;
    class edge_t;

    using node_data_t = Tnode_data;
    using edge_data_t = Tedge_data;

    using node_storage_t = std::list<node_t>;
    using edge_storage_t = std::list<edge_t>;

    using node_iterator = typename node_storage_t::iterator;
    using node_const_iterator = typename node_storage_t::const_iterator;
    using edge_iterator = typename edge_storage_t::iterator;
    using edge_const_iterator = typename edge_storage_t::const_iterator;

    using edge_iterator_list = std::list<edge_iterator>;

    class node_t {
    private:
        friend class orgraph_t;

        detail::data_storage<Tnode_data> data_;
        std::size_t id_;
        edge_iterator_list in_edges_;
        edge_iterator_list out_edges_;

    public:
        using data_type = Tnode_data;

        decltype(auto) data() noexcept {
            if constexpr (std::is_void_v<Tnode_data>) {
                return;
            } else {
                return data_.data();
            }
        }

        decltype(auto) data() const noexcept {
            if constexpr (std::is_void_v<Tnode_data>) {
                return;
            } else {
                return data_.data();
            }
        }

        const edge_iterator_list& in_edges() const noexcept { return in_edges_; }
        const edge_iterator_list& out_edges() const noexcept { return out_edges_; }

        std::size_t id() const noexcept { return id_; }

        // Конструктор доступен аллокатору std::list; структуру связей поддерживает граф.
        template <typename... Args>
        explicit node_t(std::size_t id, Args&&... args)
            : data_(std::forward<Args>(args)...), id_(id) {}
    };

    class edge_t {
    private:
        friend class orgraph_t;

        detail::data_storage<Tedge_data> data_;
        std::size_t id_;
        node_iterator pred_;
        node_iterator succ_;

        typename edge_iterator_list::iterator out_link_;
        typename edge_iterator_list::iterator in_link_;
    
    public:
        using data_type = Tedge_data;

        decltype(auto) data() noexcept {
            if constexpr (std::is_void_v<Tedge_data>) {
                return;
            } else {
                return data_.data();
            }
        }

        decltype(auto) data() const noexcept {
            if constexpr (std::is_void_v<Tedge_data>) {
                return;
            } else {
                return data_.data();
            }
        }

        // предок
        node_iterator pred() noexcept { return pred_; }
        node_const_iterator pred() const noexcept { return node_const_iterator(pred_); }

        // потомок
        node_iterator succ() noexcept { return succ_; }
        node_const_iterator succ() const noexcept { return node_const_iterator(succ_); }

        std::size_t id() const noexcept { return id_; }

        template <typename... Args>
        edge_t(std::size_t id, node_iterator pred, node_iterator succ, Args&&... args)
            : data_(std::forward<Args>(args)...), id_(id), pred_(pred), succ_(succ) {}
    };

    orgraph_t() = default;
    virtual ~orgraph_t() = default;

    orgraph_t(const orgraph_t&) = delete;
    orgraph_t& operator=(const orgraph_t&) = delete;
    orgraph_t(orgraph_t&&) = delete;
    orgraph_t& operator=(orgraph_t&&) = delete;

    node_storage_t& nodes() noexcept { return nodes_; }
    const node_storage_t& nodes() const noexcept { return nodes_; }

    edge_storage_t& edges() noexcept { return edges_; }
    const edge_storage_t& edges() const noexcept { return edges_; }

    auto begin() noexcept { return nodes_.begin(); }
    auto end() noexcept { return nodes_.end(); }
    auto begin() const noexcept { return nodes_.begin(); }
    auto end() const noexcept { return nodes_.end(); }

    // Контейнер итераторов на все узлы/дуги графа.
    std::vector<node_iterator> node_iterators() {
        return collect_iterators<node_iterator>(nodes_);
    }
    std::vector<node_const_iterator> node_iterators() const {
        return collect_iterators<node_const_iterator>(nodes_);
    }
    std::vector<edge_iterator> edge_iterators() {
        return collect_iterators<edge_iterator>(edges_);
    }
    std::vector<edge_const_iterator> edge_iterators() const {
        return collect_iterators<edge_const_iterator>(edges_);
    }

    // 1.2.6. Создание узла.
    template <typename... Args>
    node_iterator create_node(Args&&... args) {
        nodes_.emplace_back(next_node_id_++, std::forward<Args>(args)...);
        auto result = std::prev(nodes_.end());
        GRAPH_DEBUG_CHECK(check_structure());
        return result;
    }

    // 1.2.7. Создание дуги между узлами pred и succ.
    template <typename... Args>
    edge_iterator create_edge(node_iterator pred, node_iterator succ, Args&&... args) {
        GRAPH_DEBUG_CHECK(owns(pred) && owns(succ));
        edges_.emplace_back(next_edge_id_++, pred, succ, std::forward<Args>(args)...);
        auto result = std::prev(edges_.end());

        result->out_link_ = pred->out_edges_.insert(pred->out_edges_.end(), result);
        result->in_link_ = succ->in_edges_.insert(succ->in_edges_.end(), result);

        GRAPH_DEBUG_CHECK(check_structure());
        return result;
    }

    // 1.2.8. Замена предка дуги.
    void set_predecessor(edge_iterator edge, node_iterator new_pred) {
        GRAPH_DEBUG_CHECK(owns(edge) && owns(new_pred));
        edge->pred_->out_edges_.erase(edge->out_link_);
        edge->pred_ = new_pred;
        edge->out_link_ = new_pred->out_edges_.insert(new_pred->out_edges_.end(), edge);
        GRAPH_DEBUG_CHECK(check_structure());
    }

    // 1.2.9. Замена потомка дуги.
    void set_successor(edge_iterator edge, node_iterator new_succ) {
        GRAPH_DEBUG_CHECK(owns(edge) && owns(new_succ));
        edge->succ_->in_edges_.erase(edge->in_link_);
        edge->succ_ = new_succ;
        edge->in_link_ = new_succ->in_edges_.insert(new_succ->in_edges_.end(), edge);
        GRAPH_DEBUG_CHECK(check_structure());
    }

    // 1.2.10. Удаление узла вместе со всеми инцидентными дугами.
    void remove_node(node_iterator node) {
        GRAPH_DEBUG_CHECK(owns(node));

        std::vector<edge_iterator> incident;
        incident.reserve(node->in_edges_.size() + node->out_edges_.size());
        for (auto e : node->in_edges_) {
            if (std::find(incident.begin(), incident.end(), e) == incident.end()) {
                incident.push_back(e);
            }
        }
        for (auto e : node->out_edges_) {
            if (std::find(incident.begin(), incident.end(), e) == incident.end()) {
                incident.push_back(e);
            }
        }
        for (auto e : incident) {
            remove_edge(e);
        }

        nodes_.erase(node);
        GRAPH_DEBUG_CHECK(check_structure());
    }

    // 1.2.11. Удаление только дуги.
    void remove_edge(edge_iterator edge) {
        GRAPH_DEBUG_CHECK(owns(edge));
        edge->pred_->out_edges_.erase(edge->out_link_);
        edge->succ_->in_edges_.erase(edge->in_link_);
        edges_.erase(edge);
        GRAPH_DEBUG_CHECK(check_structure());
    }

    // 1.2.12. Проверка корректности всех внутренних ссылок.
    virtual bool check() const { return check_structure(); }

    // Проверка только структуры графа
    bool check_structure() const {
        std::unordered_set<const node_t*> valid_nodes;
        std::unordered_set<std::size_t> node_ids;
        for (const auto& node : nodes_) {
            if (!node_ids.insert(node.id_).second) {
                return false;
            }
            valid_nodes.insert(&node);
        }

        std::unordered_set<const edge_t*> valid_edges;
        std::unordered_set<std::size_t> edge_ids;
        for (const auto& edge : edges_) {
            if (!edge_ids.insert(edge.id_).second) {
                return false;
            }
            valid_edges.insert(&edge);
            if (!valid_nodes.count(&*edge.pred_) || !valid_nodes.count(&*edge.succ_)) {
                return false;
            }
        }

        for (auto node_it = nodes_.begin(); node_it != nodes_.end(); ++node_it) {
            const node_t& node = *node_it;

            std::unordered_set<const edge_t*> seen_in;
            for (auto eit = node.in_edges_.begin(); eit != node.in_edges_.end(); ++eit) {
                const edge_t* edge = &**eit;
                if (!valid_edges.count(edge) || !seen_in.insert(edge).second) {
                    return false;
                }
                if (node_const_iterator(edge->succ_) != node_it) {
                    return false;
                }
                if (!contains_link(node.in_edges_, edge->in_link_)) {
                    return false;
                }
            }

            std::unordered_set<const edge_t*> seen_out;
            for (auto eit = node.out_edges_.begin(); eit != node.out_edges_.end(); ++eit) {
                const edge_t* edge = &**eit;
                if (!valid_edges.count(edge) || !seen_out.insert(edge).second) {
                    return false;
                }
                if (node_const_iterator(edge->pred_) != node_it) {
                    return false;
                }
                if (!contains_link(node.out_edges_, edge->out_link_)) {
                    return false;
                }
            }
        }

        // Каждая дуга должна присутствовать и в out_edges предка, и в in_edges потомка.
        for (const auto& edge : edges_) {
            if (!contains_edge(edge.pred_->out_edges_, &edge) ||
                !contains_edge(edge.succ_->in_edges_, &edge)) {
                return false;
            }
        }

        return true;
    }

    // 1.2.13. Запись графа в формате DOT (Graphviz).
    template <typename NodeWriter, typename EdgeWriter>
    void write_dot(std::ostream& out, NodeWriter&& node_writer,
                   EdgeWriter&& edge_writer) const {
        out << "digraph G {\n";
        for (const auto& node : nodes_) {
            out << "  n" << node.id_ << " [label=\""
                << detail::escape_dot(detail::make_label(node_writer, node)) << "\"];\n";
        }
        for (const auto& edge : edges_) {
            out << "  n" << edge.pred_->id_ << " -> n" << edge.succ_->id_;
            std::string label = detail::make_label(edge_writer, edge);
            if (!label.empty()) {
                out << " [label=\"" << detail::escape_dot(label) << "\"]";
            }
            out << ";\n";
        }
        out << "}\n";
    }

    template <typename NodeWriter, typename EdgeWriter>
    void write_dot(const std::string& path, NodeWriter&& node_writer,
                   EdgeWriter&& edge_writer) const {
        std::ofstream out(path);
        if (!out) {
            throw std::runtime_error("cannot open DOT file: " + path);
        }
        write_dot(out, std::forward<NodeWriter>(node_writer),
                  std::forward<EdgeWriter>(edge_writer));
    }

private:
    template <typename Iterator, typename Storage>
    static std::vector<Iterator> collect_iterators(Storage& storage) {
        std::vector<Iterator> result;
        result.reserve(storage.size());
        for (auto it = storage.begin(); it != storage.end(); ++it) {
            result.push_back(it);
        }
        return result;
    }

    template <typename List>
    static bool contains_link(const List& list,
                              typename edge_iterator_list::const_iterator link) {
        for (auto it = list.begin(); it != list.end(); ++it) {
            if (it == link) {
                return true;
            }
        }
        return false;
    }

    static bool contains_edge(const edge_iterator_list& list, const edge_t* edge) {
        return std::any_of(list.begin(), list.end(),
                           [edge](edge_iterator it) { return &*it == edge; });
    }

    std::size_t next_node_id_ = 0;
    std::size_t next_edge_id_ = 0;

protected:
    bool owns(node_iterator it) const {
        return std::any_of(nodes_.begin(), nodes_.end(),
                           [it](const node_t& node) { return &node == &*it; });
    }

    bool owns(edge_iterator it) const {
        return std::any_of(edges_.begin(), edges_.end(),
                           [it](const edge_t& edge) { return &edge == &*it; });
    }

    node_storage_t nodes_;
    edge_storage_t edges_;
};

}
