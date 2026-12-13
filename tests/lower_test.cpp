#include "lower.hpp"

#include <gtest/gtest.h>

#include <string>

namespace {

hir::operation_t make(hir::op_kind kind, int dst = -1, int first = -1,
                      int second = -1) {
    hir::operation_t op;
    op.kind = kind;
    op.dst = dst;
    op.first = first;
    op.second = second;
    return op;
}

TEST(LowerTest, AllocatesRegistersAndStackSlots) {
    hir::module_t module;
    const int c5 = module.add_object([] {
        hir::object_t object;
        object.kind = hir::object_t::storage::constant;
        object.name = "c5";
        object.value = 5;
        return object;
    }());
    const int temp = module.add_object([] {
        hir::object_t object;
        object.kind = hir::object_t::storage::local;
        object.name = "t1";
        return object;
    }());
    const int addressed = module.add_object([] {
        hir::object_t object;
        object.kind = hir::object_t::storage::local;
        object.name = "v2";
        return object;
    }());
    const int array = module.add_object([] {
        hir::object_t object;
        object.kind = hir::object_t::storage::local;
        object.name = "v3";
        object.storage_size = 32;
        return object;
    }());

    hir::function_t function;
    function.name = "ilyxa_test";
    function.locals = {temp, addressed, array};
    function.operations.push_back(make(hir::op_kind::mov, temp, c5));
    function.operations.push_back(make(hir::op_kind::lea, temp, addressed));
    function.operations.push_back(make(hir::op_kind::store64, -1, temp, array));
    function.operations.push_back(make(hir::op_kind::ret));
    module.functions.push_back(function);

    const auto stats = backend::lower_to_lir(module);
    EXPECT_GE(stats.registers_allocated, 1);
    EXPECT_GE(stats.stack_slots_created, 2);

    const auto& lowered = module.functions.front();
    EXPECT_GE(lowered.frame_size_object, 0);
    EXPECT_FALSE(lowered.allocated_registers.empty());
    EXPECT_EQ(module.objects[static_cast<std::size_t>(addressed)].kind,
              hir::object_t::storage::stack_slot);
    EXPECT_EQ(module.objects[static_cast<std::size_t>(array)].kind,
              hir::object_t::storage::stack_slot);
    EXPECT_TRUE(module.objects[static_cast<std::size_t>(addressed)].name.find("r[14]") !=
                std::string::npos);
}

} // namespace
