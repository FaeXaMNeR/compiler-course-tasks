#include "optimize.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

using hir::op_kind;

hir::object_t physical(std::string name) {
    hir::object_t object;
    object.kind = hir::object_t::storage::physical;
    object.name = std::move(name);
    return object;
}

hir::object_t local(std::string name) {
    hir::object_t object;
    object.kind = hir::object_t::storage::local;
    object.name = std::move(name);
    return object;
}

hir::object_t constant(uint64_t value, std::string name) {
    hir::object_t object;
    object.kind = hir::object_t::storage::constant;
    object.name = std::move(name);
    object.value = value;
    return object;
}

hir::operation_t make(op_kind kind, int dst = -1, int first = -1,
                      int second = -1) {
    hir::operation_t op;
    op.kind = kind;
    op.dst = dst;
    op.first = first;
    op.second = second;
    return op;
}

bool stores_constant(const hir::module_t& module, uint64_t value) {
    for (const auto& function : module.functions) {
        for (const auto& op : function.operations) {
            if (op.kind != op_kind::store8 && op.kind != op_kind::store32 &&
                op.kind != op_kind::store64) {
                continue;
            }
            if (op.first < 0) {
                continue;
            }
            const auto& source = module.objects[static_cast<std::size_t>(op.first)];
            if (source.kind == hir::object_t::storage::constant &&
                source.value == value) {
                return true;
            }
        }
    }
    return false;
}

bool has_op(const hir::module_t& module, op_kind kind, int dst) {
    for (const auto& function : module.functions) {
        for (const auto& op : function.operations) {
            if (op.kind == kind && op.dst == dst) {
                return true;
            }
        }
    }
    return false;
}

TEST(OptimizerTest, PropagatesAndFoldsConstants) {
    hir::module_t module;
    const int c2 = module.add_object(constant(2, "c2"));
    const int c3 = module.add_object(constant(3, "c3"));
    const int a = module.add_object(local("a"));
    const int b = module.add_object(local("b"));
    const int sum = module.add_object(local("sum"));
    const int base = module.add_object(local("base"));

    hir::function_t function;
    function.name = "ilyxa_test";
    function.parameters = {base};
    function.locals = {a, b, sum};
    function.operations.push_back(make(op_kind::mov, a, c2));
    function.operations.push_back(make(op_kind::mov, b, c3));
    function.operations.push_back(make(op_kind::add, sum, a, b));
    function.operations.push_back(make(op_kind::store64, -1, sum, base));
    function.operations.push_back(make(op_kind::ret));
    module.functions.push_back(function);

    const auto stats = backend::optimize_hir(module);
    EXPECT_GT(stats.constant_folded, 0);
    EXPECT_TRUE(stores_constant(module, 5));
    EXPECT_FALSE(has_op(module, op_kind::add, sum));
}

TEST(OptimizerTest, SimplifiesAlgebraicIdentities) {
    hir::module_t module;
    const int zero = module.add_object(constant(0, "zero"));
    const int x = module.add_object(local("x"));
    const int base = module.add_object(local("base"));
    const int plus_zero = module.add_object(local("plus_zero"));
    const int times_zero = module.add_object(local("times_zero"));
    const int self_eq = module.add_object(local("self_eq"));

    hir::function_t function;
    function.name = "ilyxa_test";
    function.parameters = {x, base};
    function.locals = {plus_zero, times_zero, self_eq};
    function.operations.push_back(make(op_kind::add, plus_zero, x, zero));
    function.operations.push_back(make(op_kind::mul, times_zero, x, zero));
    function.operations.push_back(make(op_kind::cmp_eq, self_eq, x, x));
    function.operations.push_back(make(op_kind::store64, -1, plus_zero, base));
    function.operations.push_back(make(op_kind::store64, -1, times_zero, base));
    function.operations.push_back(make(op_kind::store64, -1, self_eq, base));
    function.operations.push_back(make(op_kind::ret));
    module.functions.push_back(function);

    const auto stats = backend::optimize_hir(module);
    EXPECT_GT(stats.algebra_simplified, 0);
    EXPECT_FALSE(has_op(module, op_kind::add, plus_zero));
    EXPECT_FALSE(has_op(module, op_kind::mul, times_zero));
    EXPECT_FALSE(has_op(module, op_kind::cmp_eq, self_eq));
    EXPECT_TRUE(stores_constant(module, 0));
    EXPECT_TRUE(stores_constant(module, 1));
}

TEST(OptimizerTest, RemovesLocallyDeadDefinitions) {
    hir::module_t module;
    const int r0 = module.add_object(physical("r[0]"));
    const int c7 = module.add_object(constant(7, "c7"));
    const int dead = module.add_object(local("dead"));
    const int live = module.add_object(local("live"));

    hir::function_t function;
    function.name = "ilyxa_test";
    function.parameters = {live};
    function.locals = {dead};
    function.operations.push_back(make(op_kind::mov, dead, c7));
    function.operations.push_back(make(op_kind::mov, r0, live));
    function.operations.push_back(make(op_kind::ret));
    module.functions.push_back(function);

    const auto stats = backend::optimize_hir(module);
    EXPECT_GT(stats.dead_removed, 0);
    EXPECT_FALSE(has_op(module, op_kind::mov, dead));
    EXPECT_TRUE(has_op(module, op_kind::mov, r0));
}

TEST(OptimizerTest, StrengthReducesPowerOfTwo) {
    hir::module_t module;
    const int four = module.add_object(constant(4, "four"));
    const int x = module.add_object(local("x"));
    const int base = module.add_object(local("base"));
    const int result = module.add_object(local("result"));

    hir::function_t function;
    function.name = "ilyxa_test";
    function.parameters = {x, base};
    function.locals = {result};
    function.operations.push_back(make(op_kind::mul, result, x, four));
    function.operations.push_back(make(op_kind::store64, -1, result, base));
    function.operations.push_back(make(op_kind::ret));
    module.functions.push_back(function);

    const auto stats = backend::optimize_hir(module);
    EXPECT_GT(stats.strength_reduced, 0);
    EXPECT_FALSE(has_op(module, op_kind::mul, result));
    EXPECT_TRUE(has_op(module, op_kind::shl, result));
}

TEST(OptimizerTest, StrengthReducesMultiplyByFive) {
    hir::module_t module;
    const int five = module.add_object(constant(5, "five"));
    const int x = module.add_object(local("x"));
    const int base = module.add_object(local("base"));
    const int result = module.add_object(local("result"));

    hir::function_t function;
    function.name = "ilyxa_test";
    function.parameters = {x, base};
    function.locals = {result};
    function.operations.push_back(make(op_kind::mul, result, x, five));
    function.operations.push_back(make(op_kind::store64, -1, result, base));
    function.operations.push_back(make(op_kind::ret));
    module.functions.push_back(function);

    const auto stats = backend::optimize_hir(module);
    EXPECT_GT(stats.strength_reduced, 0);
    EXPECT_FALSE(has_op(module, op_kind::mul, result));
    EXPECT_TRUE(has_op(module, op_kind::shl, result));
    EXPECT_TRUE(has_op(module, op_kind::add, result));
}

TEST(OptimizerTest, RemovesUnreachableCode) {
    hir::module_t module;
    const int c7 = module.add_object(constant(7, "c7"));
    const int dead = module.add_object(local("dead"));

    hir::function_t function;
    function.name = "ilyxa_test";
    function.locals = {dead};
    auto dead_label = make(op_kind::label);
    dead_label.text = "Ldead";
    function.operations.push_back(make(op_kind::ret));
    function.operations.push_back(dead_label);
    function.operations.push_back(make(op_kind::mov, dead, c7));
    function.operations.push_back(make(op_kind::ret));
    module.functions.push_back(function);

    const auto stats = backend::optimize_hir(module);
    EXPECT_GT(stats.unreachable_removed, 0);
    EXPECT_FALSE(has_op(module, op_kind::mov, dead));
}

TEST(OptimizerTest, DoesNotRemoveSideEffects) {
    hir::module_t module;
    const int c1 = module.add_object(constant(1, "c1"));
    const int unused = module.add_object(local("unused"));

    hir::function_t function;
    function.name = "ilyxa_test";
    function.locals = {unused};
    function.operations.push_back(make(op_kind::mov, unused, c1));
    function.operations.push_back(make(op_kind::call, -1, -1, -1));
    function.operations.back().text = "ilyxa_printi";
    function.operations.push_back(make(op_kind::ret));
    module.functions.push_back(function);

    backend::optimize_hir(module);
    EXPECT_TRUE(has_op(module, op_kind::call, -1));
}

} // namespace
