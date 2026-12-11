#include "cfg.hpp"
#include "verify.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using hir::op_kind;

hir::object_t typed_local(const std::string& name, frontend::fundamental_type type) {
    hir::object_t object;
    object.kind = hir::object_t::storage::local;
    object.name = name;
    object.type.value = type;
    object.typed = true;
    return object;
}

hir::operation_t op(op_kind kind, int dst = -1, int first = -1, int second = -1) {
    hir::operation_t result;
    result.kind = kind;
    result.dst = dst;
    result.first = first;
    result.second = second;
    return result;
}

hir::operation_t label(const std::string& name) {
    hir::operation_t result;
    result.kind = op_kind::label;
    result.text = name;
    return result;
}

TEST(HirTest, BuildsCfgBlocksAndEdges) {
    hir::module_t module;
    const int flag = module.add_object(typed_local("flag", frontend::fundamental_type::bool_));
    const int x = module.add_object(typed_local("x", frontend::fundamental_type::i32));

    hir::function_t function;
    function.name = "ilyxa_test";
    function.locals = {flag, x};
    function.operations.push_back(label("L0"));
    function.operations.push_back(op(op_kind::cmp_eq, flag, x, x));
    auto branch = op(op_kind::br, -1, flag);
    branch.text = "L1";
    branch.text2 = "L2";
    function.operations.push_back(branch);
    function.operations.push_back(label("L1"));
    auto jump = op(op_kind::jmp);
    jump.text = "L2";
    function.operations.push_back(jump);
    function.operations.push_back(label("L2"));
    function.operations.push_back(op(op_kind::ret));

    const auto cfg = backend::build_cfg(function);
    ASSERT_EQ(cfg.blocks.size(), 3u);
    EXPECT_EQ(cfg.blocks[0].label, "L0");
    EXPECT_EQ(cfg.blocks[0].successors.size(), 2u);
    EXPECT_EQ(cfg.blocks[0].edge_labels[0], "true");
    EXPECT_EQ(cfg.blocks[0].edge_labels[1], "false");
    EXPECT_EQ(cfg.blocks[1].successors.size(), 1u);
    EXPECT_TRUE(cfg.blocks[2].successors.empty());

    const std::string dot = backend::cfg_to_dot(function, cfg);
    EXPECT_NE(dot.find("digraph G"), std::string::npos);
    EXPECT_NE(dot.find("->"), std::string::npos);
}

TEST(HirTest, InsertsLabelAfterUnlabeledTerminator) {
    hir::module_t module;
    hir::function_t function;
    function.name = "ilyxa_test";
    function.operations.push_back(label("L0"));
    auto jump = op(op_kind::jmp);
    jump.text = "L1";
    function.operations.push_back(jump);
    function.operations.push_back(op(op_kind::ret));
    function.operations.push_back(label("L1"));
    function.operations.push_back(op(op_kind::ret));

    const auto cfg = backend::build_cfg(function);
    ASSERT_EQ(cfg.blocks.size(), 3u);
    EXPECT_EQ(cfg.blocks[1].label, "Lcfg0");
}

TEST(HirTest, VerifiesBranchConditionType) {
    hir::module_t module;
    const int bad = module.add_object(typed_local("bad", frontend::fundamental_type::i32));
    hir::function_t function;
    function.name = "ilyxa_test";
    function.locals = {bad};
    auto branch = op(op_kind::br, -1, bad);
    branch.text = "L1";
    branch.text2 = "L2";
    function.operations.push_back(label("L0"));
    function.operations.push_back(branch);
    function.operations.push_back(label("L1"));
    function.operations.push_back(op(op_kind::ret));
    function.operations.push_back(label("L2"));
    function.operations.push_back(op(op_kind::ret));
    module.functions.push_back(function);

    const auto diagnostics = backend::verify_hir(module);
    ASSERT_EQ(diagnostics.size(), 1u);
    EXPECT_NE(diagnostics[0].message.find("bool"), std::string::npos);
}

TEST(HirTest, DetectsUseBeforeDefinition) {
    hir::module_t module;
    const int a = module.add_object(typed_local("t1", frontend::fundamental_type::i32));
    const int b = module.add_object(typed_local("t2", frontend::fundamental_type::i32));
    const int result = module.add_object(typed_local("t3", frontend::fundamental_type::i32));

    hir::function_t function;
    function.name = "ilyxa_test";
    function.locals = {a, b, result};
    function.operations.push_back(op(op_kind::add, result, a, b));
    function.operations.push_back(op(op_kind::ret));
    module.functions.push_back(function);

    const auto diagnostics = backend::verify_hir(module);
    EXPECT_GE(diagnostics.size(), 2u);
    bool found = false;
    for (const auto& diagnostic : diagnostics) {
        if (diagnostic.message.find("before its definition") != std::string::npos) {
            found = true;
        }
    }
    EXPECT_TRUE(found);
}

} // namespace
