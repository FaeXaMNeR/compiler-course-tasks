#include "tree.hpp"

#include <gtest/gtest.h>

#include <sstream>
#include <string>

namespace {

using test_tree = tree::tree_t<std::string, int>;

TEST(TreeTest, EmptyTreeIsValidAndHasNoRoot) {
    test_tree t;
    EXPECT_FALSE(t.has_root());
    EXPECT_FALSE(t.root().has_value());
    EXPECT_TRUE(t.check());
}

TEST(TreeTest, FirstNodeBecomesRootAndChildrenAreConnected) {
    test_tree t;
    auto root = t.create_node("root");
    auto left = t.add_child(root, "left");
    auto right = t.add_child(root, "right");
    auto leaf = t.add_child(left, "leaf");

    ASSERT_TRUE(t.root().has_value());
    EXPECT_EQ(*t.root(), root);
    EXPECT_EQ((*t.root())->data(), "root");
    EXPECT_EQ(root->out_edges().size(), 2u);
    EXPECT_EQ(left->out_edges().size(), 1u);
    EXPECT_EQ(leaf->in_edges().size(), 1u);
    EXPECT_EQ(right->in_edges().size(), 1u);
    EXPECT_TRUE(t.check());
}

TEST(TreeTest, SetRootChangesRootGetter) {
    test_tree t;
    t.create_node("old");
    auto new_root = t.create_node("new");
    t.set_root(new_root);

    // Старый корень и новый узел не связаны: это корректное дерево из двух компонент
    // с точки зрения структуры графа, но проверка дерева требует одной связной компоненты.
    EXPECT_EQ(*t.root(), new_root);
    EXPECT_FALSE(t.check());
}

TEST(TreeTest, CheckDetectsCycle) {
    test_tree t;
    auto root = t.create_node("root");
    auto child = t.add_child(root, "child");
    auto grandchild = t.add_child(child, "grandchild");
    t.create_edge(grandchild, root, 99); // замыкаем цикл

    EXPECT_FALSE(t.check());
}

TEST(TreeTest, CheckDetectsMultipleParents) {
    test_tree t;
    auto root = t.create_node("root");
    auto a = t.add_child(root, "a");
    auto b = t.add_child(root, "b");
    t.create_edge(a, b, 3); // у b теперь два предка

    EXPECT_FALSE(t.check());
}

TEST(TreeTest, RemoveNodeDeletesWholeSubtree) {
    test_tree t;
    auto root = t.create_node("root");
    auto branch = t.add_child(root, "branch");
    auto leaf1 = t.add_child(branch, "leaf1");
    auto leaf2 = t.add_child(leaf1, "leaf2");
    auto other = t.add_child(root, "other");

    t.remove_node(branch);

    EXPECT_EQ(t.nodes().size(), 2u);
    EXPECT_EQ(t.edges().size(), 1u);
    EXPECT_EQ(root->data(), "root");
    EXPECT_EQ(other->data(), "other");
    EXPECT_EQ(root->out_edges().size(), 1u);
    EXPECT_EQ((*root->out_edges().begin())->succ(), other);
    EXPECT_TRUE(t.check());
}

TEST(TreeTest, RemoveRootLeavesEmptyTree) {
    test_tree t;
    auto root = t.create_node("only");
    t.remove_node(root);

    EXPECT_TRUE(t.nodes().empty());
    EXPECT_FALSE(t.has_root());
    EXPECT_TRUE(t.check());
}

TEST(TreeTest, TreeInheritsGraphInterface) {
    test_tree t;
    auto root = t.create_node("root");
    t.add_child(root, "child");

    // Наследник сохраняет возможности ориентированного графа.
    auto node_iters = t.node_iterators();
    auto edge_iters = t.edge_iterators();
    EXPECT_EQ(node_iters.size(), 2u);
    EXPECT_EQ(edge_iters.size(), 1u);
    EXPECT_EQ(edge_iters[0]->pred(), root);

    std::ostringstream dot;
    t.write_dot(dot,
                [](const std::string& name) { return name; },
                [](int weight) { return std::to_string(weight); });
    // Идентификаторы в DOT — внутренние, а данные узлов выводятся как подписи.
    EXPECT_NE(dot.str().find("n0 -> n1"), std::string::npos);
    EXPECT_NE(dot.str().find("label=\"root\""), std::string::npos);
    EXPECT_NE(dot.str().find("label=\"child\""), std::string::npos);
}

} // namespace
