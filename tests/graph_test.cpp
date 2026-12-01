#include "graph.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace {

// Проверка SFINAE-ограничения на типы пользовательских данных.
template <typename N, typename E, typename = void>
struct can_create_graph : std::false_type {};

template <typename N, typename E>
struct can_create_graph<N, E, std::void_t<decltype(sizeof(graph::orgraph_t<N, E>))>>
    : std::true_type {};

struct noncopyable {
    noncopyable() = default;
    noncopyable(const noncopyable&) = delete;
    noncopyable& operator=(const noncopyable&) = delete;
};

static_assert(can_create_graph<int, int>::value);
static_assert(can_create_graph<void, void>::value);
static_assert(can_create_graph<std::string, std::string>::value);
static_assert(!can_create_graph<noncopyable, int>::value);
static_assert(!can_create_graph<int, noncopyable>::value);

TEST(GraphTest, OnlyValidDataTypesCanBeInstantiated) {
    EXPECT_TRUE((can_create_graph<int, std::string>::value));
}

TEST(GraphTest, CreateNodeWithArgumentsAndAccessData) {
    graph::orgraph_t<std::string, int> g;

    auto node = g.create_node(3, 'x');
    EXPECT_EQ(node->data(), "xxx");
    EXPECT_TRUE(node->in_edges().empty());
    EXPECT_TRUE(node->out_edges().empty());
    EXPECT_EQ(g.nodes().size(), 1u);
    EXPECT_TRUE(g.check());
}

TEST(GraphTest, NodeDataIsMutable) {
    graph::orgraph_t<int, int> g;
    auto node = g.create_node(1);
    node->data() = 42;
    EXPECT_EQ(node->data(), 42);
}

TEST(GraphTest, EdgesStoreEndpointsAndAdjacency) {
    graph::orgraph_t<std::string, int> g;
    auto a = g.create_node("A");
    auto b = g.create_node("B");
    auto c = g.create_node("C");

    auto ab = g.create_edge(a, b, 10);
    auto bc = g.create_edge(b, c, 20);
    auto ca = g.create_edge(c, a, 30);
    auto loop = g.create_edge(a, a, 40); // петля

    EXPECT_EQ(g.edges().size(), 4u);
    EXPECT_EQ(ab->pred(), a);
    EXPECT_EQ(ab->succ(), b);
    EXPECT_EQ(ab->data(), 10);
    EXPECT_EQ(a->out_edges().size(), 2u);
    EXPECT_EQ(a->in_edges().size(), 2u);
    EXPECT_EQ(b->in_edges().size(), 1u);
    EXPECT_EQ(b->out_edges().size(), 1u);

    // Данные дуги доступны на изменение.
    bc->data() = 21;
    EXPECT_EQ(bc->data(), 21);

    // Петля присутствует и во входящих, и в исходящих списках узла.
    EXPECT_NE(std::find(a->in_edges().begin(), a->in_edges().end(), loop),
              a->in_edges().end());
    EXPECT_NE(std::find(a->out_edges().begin(), a->out_edges().end(), loop),
              a->out_edges().end());
    EXPECT_TRUE(g.check());
}

TEST(GraphTest, ReplacePredecessorAndSuccessor) {
    graph::orgraph_t<int, int> g;
    auto n0 = g.create_node(0);
    auto n1 = g.create_node(1);
    auto n2 = g.create_node(2);
    auto n3 = g.create_node(3);

    auto edge = g.create_edge(n0, n1, 7);
    g.set_predecessor(edge, n2);
    EXPECT_EQ(edge->pred(), n2);
    EXPECT_EQ(edge->succ(), n1);
    EXPECT_TRUE(n0->out_edges().empty());
    EXPECT_EQ(n2->out_edges().size(), 1u);
    EXPECT_EQ(n1->in_edges().size(), 1u);

    g.set_successor(edge, n3);
    EXPECT_EQ(edge->pred(), n2);
    EXPECT_EQ(edge->succ(), n3);
    EXPECT_TRUE(n1->in_edges().empty());
    EXPECT_EQ(n3->in_edges().size(), 1u);
    EXPECT_TRUE(g.check());
}

TEST(GraphTest, RemoveEdgeKeepsOtherIteratorsValid) {
    graph::orgraph_t<int, int> g;
    auto n0 = g.create_node(0);
    auto n1 = g.create_node(1);
    auto n2 = g.create_node(2);
    auto e0 = g.create_edge(n0, n1, 10);
    auto e1 = g.create_edge(n1, n2, 20);

    g.remove_edge(e0);

    EXPECT_EQ(g.edges().size(), 1u);
    EXPECT_TRUE(n0->out_edges().empty());
    EXPECT_TRUE(n1->in_edges().empty());
    EXPECT_EQ(e1->data(), 20);     // итератор на оставшуюся дугу работает
    EXPECT_EQ(n0->data(), 0);      // итераторы на узлы не инвалидировались
    EXPECT_EQ(n2->data(), 2);
    EXPECT_TRUE(g.check());
}

TEST(GraphTest, RemoveNodeRemovesAllIncidentEdges) {
    graph::orgraph_t<int, int> g;
    std::vector<graph::orgraph_t<int, int>::node_iterator> nodes;
    for (int i = 0; i < 4; ++i) {
        nodes.push_back(g.create_node(i));
    }
    using edge_iterator = graph::orgraph_t<int, int>::edge_iterator;
    std::vector<edge_iterator> edges;
    edges.push_back(g.create_edge(nodes[0], nodes[1], 0));
    edges.push_back(g.create_edge(nodes[1], nodes[2], 1));
    edges.push_back(g.create_edge(nodes[2], nodes[1], 2)); // Cycle
    edges.push_back(g.create_edge(nodes[1], nodes[1], 3)); // Loop
    edges.push_back(g.create_edge(nodes[3], nodes[0], 4)); // Survives

    g.remove_node(nodes[1]);

    EXPECT_EQ(g.nodes().size(), 3u);
    EXPECT_EQ(g.edges().size(), 1u);
    EXPECT_EQ(edges[4]->data(), 4);
    EXPECT_TRUE(nodes[0]->out_edges().empty());
    EXPECT_TRUE(nodes[2]->in_edges().empty());
    EXPECT_EQ(nodes[3]->data(), 3);
    EXPECT_TRUE(g.check());
}

TEST(GraphTest, IteratorsOverAllNodesAndEdges) {
    graph::orgraph_t<int, void> g;
    auto n0 = g.create_node(0);
    g.create_node(1);
    g.create_edge(n0, std::prev(g.nodes().end()));

    auto node_iters = g.node_iterators();
    auto edge_iters = g.edge_iterators();
    ASSERT_EQ(node_iters.size(), 2u);
    ASSERT_EQ(edge_iters.size(), 1u);
    EXPECT_EQ(node_iters[0]->data(), 0);
    EXPECT_EQ(node_iters[1]->data(), 1);
    EXPECT_EQ(edge_iters[0]->pred(), node_iters[0]);
}

TEST(GraphTest, ConstIteratorsAndConstDataAccess) {
    graph::orgraph_t<std::string, int> g;
    auto a = g.create_node("A");
    auto b = g.create_node("B");
    g.create_edge(a, b, 5);

    const auto& cg = g;
    auto nodes = cg.node_iterators();
    auto edges = cg.edge_iterators();
    ASSERT_EQ(nodes.size(), 2u);
    ASSERT_EQ(edges.size(), 1u);
    EXPECT_EQ(nodes[0]->data(), "A");
    EXPECT_EQ(edges[0]->data(), 5);
    EXPECT_EQ(edges[0]->pred(), nodes[0]);
    EXPECT_EQ(edges[0]->succ(), nodes[1]);
    EXPECT_TRUE(cg.check());

    for (const auto& node : cg) {
        EXPECT_FALSE(node.data().empty());
    }
}

TEST(GraphTest, VoidDataIsSupportedForNodesAndEdges) {
    graph::orgraph_t<void, void> g;
    auto n0 = g.create_node();
    auto n1 = g.create_node();
    g.create_edge(n0, n1);
    EXPECT_EQ(g.nodes().size(), 2u);
    EXPECT_EQ(g.edges().size(), 1u);
    EXPECT_TRUE(g.check());

    std::ostringstream out;
    g.write_dot(out, []() { return "node"; }, []() { return std::string(); });
    EXPECT_NE(out.str().find("n0 -> n1"), std::string::npos);
}

TEST(GraphTest, WriteDotUsesProvidedNameFunctors) {
    graph::orgraph_t<std::string, int> g;
    auto a = g.create_node("A");
    auto b = g.create_node("B\"x");
    g.create_edge(a, b, 7);

    std::ostringstream out;
    g.write_dot(out,
                [](const std::string& name) { return name; },
                [](int weight) { return std::to_string(weight); });

    const std::string expected =
        "digraph G {\n"
        "  n0 [label=\"A\"];\n"
        "  n1 [label=\"B\\\"x\"];\n"
        "  n0 -> n1 [label=\"7\"];\n"
        "}\n";
    EXPECT_EQ(out.str(), expected);
}

TEST(GraphTest, WriteDotToFile) {
    graph::orgraph_t<int, int> g;
    auto node = g.create_node(7);
    g.create_edge(node, node, 1);

    const auto path = std::filesystem::temp_directory_path() / "orgraph_test.dot";
    g.write_dot(path.string(),
                [](int value) { return std::to_string(value); },
                [](int value) { return std::to_string(value); });

    std::ifstream in(path);
    ASSERT_TRUE(in.good());
    const std::string content{std::istreambuf_iterator<char>(in),
                              std::istreambuf_iterator<char>()};
    EXPECT_NE(content.find("digraph G"), std::string::npos);
    EXPECT_NE(content.find("n0 -> n0 [label=\"1\"]"), std::string::npos);
    std::filesystem::remove(path);
}

} // namespace
