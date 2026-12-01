#include "graph.hpp"
#include "tree.hpp"
#include <iostream>
#include <string>

int main() {
    // Пример работы с графами
    using CityGraph = graph::orgraph_t<std::string, int>;
    CityGraph cities;

    auto moscow   = cities.create_node("Moscow");
    auto spb      = cities.create_node("Saint-Petersburg");
    auto kazan    = cities.create_node("Kazan");
    auto novsk    = cities.create_node("Novosibirsk");
    auto ekb      = cities.create_node("Ekaterinburg");

    moscow->data() = "Moscow (capital)";

    auto e1 = cities.create_edge(moscow, spb,   700);
    auto e2 = cities.create_edge(moscow, kazan, 800);
    auto e3 = cities.create_edge(kazan,  ekb,   900);
    auto e4 = cities.create_edge(ekb,    novsk, 1500);
    auto e5 = cities.create_edge(novsk,  spb,   3300);

    std::cout << "=== City graph ===\n";
    for (const auto& node : cities.nodes()) {
        std::cout << "City: " << node.data() << " (id=" << node.id() << ")\n";
        for (auto edge_it : node.out_edges()) {
            const auto& edge = *edge_it;
            std::cout << "   -> " << edge.succ()->data()
                      << "  [distance = " << edge.data() << " km]\n";
        }
    }

    // Было: Moscow -> Kazan. Стало: Moscow -> Ekaterinburg.
    cities.set_successor(e2, ekb);
    e2->data() = 1800; // обновим расстояние
    std::cout << "\nAfter redirecting Moscow->Kazan to Moscow->Ekaterinburg:\n";
    for (auto edge_it : moscow->out_edges()) {
        std::cout << "   -> " << edge_it->succ()->data()
                  << "  [" << edge_it->data() << " km]\n";
    }

    cities.remove_node(kazan);
    std::cout << "\nAfter removing Kazan, total edges: "
              << cities.edges().size() << "\n";

    // Проверка целостности
    std::cout << "Graph structure valid: "
              << (cities.check() ? "YES" : "NO") << "\n";

    // Экспорт в DOT для Graphviz.
    cities.write_dot("../graphdots/cities.dot",
        [](const std::string& name) { return name; },           // подпись узла
        [](const int& dist)     { return std::to_string(dist); } // подпись ребра
    );
    std::cout << "Graph written to cities.dot\n\n";


    
    // Дерево
    using OrgTree = tree::tree_t<std::string, int>;
    OrgTree org;

    // Первый созданный узел автоматически становится корнем.
    auto ceo = org.create_node("CEO");

    auto cto = org.add_child(ceo, "CTO");
    auto cfo = org.add_child(ceo, "CFO");
    auto coo = org.add_child(ceo, "COO");

    auto dev1 = org.add_child(cto, "Backend Team");
    auto dev2 = org.add_child(cto, "Frontend Team");
    auto qa   = org.add_child(cto, "QA Team");

    auto acc = org.add_child(cfo, "Accounting");
    auto fin = org.add_child(cfo, "Finance");

    auto assign_budget = [](auto parent, const std::string& child_name, int budget) {
        for (auto edge_it : parent->out_edges()) {
            if (edge_it->succ()->data() == child_name) {
                edge_it->data() = budget;
                return;
            }
        }
    };
    assign_budget(ceo, "CTO", 5000);
    assign_budget(ceo, "CFO", 3000);
    assign_budget(ceo, "COO", 2000);
    assign_budget(cto, "Backend Team", 2000);
    assign_budget(cto, "Frontend Team", 1500);
    assign_budget(cto, "QA Team",       800);
    assign_budget(cfo, "Accounting",    1000);
    assign_budget(cfo, "Finance",       1200);

    // Печать дерева через рекурсивный обход.
    std::function<void(OrgTree::node_iterator, int)> print_tree =
        [&](OrgTree::node_iterator node, int depth) {
            std::cout << std::string(depth * 2, ' ')
                      << node->data() << "\n";
            for (auto edge_it : node->out_edges()) {
                std::cout << std::string((depth + 1) * 2, ' ')
                          << "[budget: " << edge_it->data() << "]\n";
                print_tree(edge_it->succ(), depth + 1);
            }
        };

    if (org.has_root()) {
        print_tree(*org.root(), 0);
    }

    // Проверка, что это действительно дерево.
    std::cout << "\nTree structure valid: "
              << (org.check() ? "YES" : "NO") << "\n";

    // Удалим целое поддерево
    org.remove_node(dev2);
    std::cout << "After removing Frontend Team, total nodes: "
              << org.nodes().size() << "\n";

    // Экспорт в DOT.
    org.write_dot("../graphdots/org.dot",
        [](const std::string& name) { return name; },
        [](const int& budget)       { return "$" + std::to_string(budget); }
    );
    std::cout << "Tree written to org.dot\n";

    return 0;
}