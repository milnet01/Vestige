// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_entity_actions.cpp
/// @brief Unit tests for EntityActions utilities (multi-delete root canonicalisation).
#include "editor/entity_actions.h"
#include "editor/commands/composite_command.h"
#include "editor/commands/delete_entity_command.h"
#include "editor/command_history.h"
#include "editor/commands/group_entities_command.h"
#include "editor/selection.h"
#include "scene/scene.h"
#include "scene/entity.h"

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;

// Phase 10.9 Slice 12 Ed3 — multi-delete root canonicalisation
// ---------------------------------------------------------------------------
// Selecting a parent + descendant and pressing Delete must drop the
// descendant from the operation list — its parent's recursive removal
// already wipes it, and a second DeleteEntityCommand on a freed id fails
// undo silently. `EntityActions::filterToRootEntities` and
// `EntityActions::buildDeleteCommand` close the gap.

TEST(EntityActionsFilterRoots, KeepsDisjointSiblings_Ed3)
{
    Scene scene("Test");
    Entity* a = scene.createEntity("A");
    Entity* b = scene.createEntity("B");
    Entity* c = scene.createEntity("C");

    auto roots = EntityActions::filterToRootEntities(scene,
        {a->getId(), b->getId(), c->getId()});

    ASSERT_EQ(roots.size(), 3u);
    EXPECT_EQ(roots[0], a->getId());
    EXPECT_EQ(roots[1], b->getId());
    EXPECT_EQ(roots[2], c->getId());
}

TEST(EntityActionsFilterRoots, DropsDescendantOfSelectedParent_Ed3)
{
    Scene scene("Test");
    Entity* parent = scene.createEntity("Parent");
    Entity* child = scene.createEntity("Child");
    Entity* grandchild = scene.createEntity("Grandchild");
    ASSERT_TRUE(scene.reparentEntity(child->getId(), parent->getId()));
    ASSERT_TRUE(scene.reparentEntity(grandchild->getId(), child->getId()));

    // Selecting Parent + Child + Grandchild should leave just Parent.
    auto roots = EntityActions::filterToRootEntities(scene,
        {parent->getId(), child->getId(), grandchild->getId()});

    ASSERT_EQ(roots.size(), 1u);
    EXPECT_EQ(roots[0], parent->getId());
}

TEST(EntityActionsFilterRoots, KeepsChildWhenParentNotSelected_Ed3)
{
    Scene scene("Test");
    Entity* parent = scene.createEntity("Parent");
    Entity* child = scene.createEntity("Child");
    ASSERT_TRUE(scene.reparentEntity(child->getId(), parent->getId()));

    // Only the child is selected — parent stays put. Child is its own root
    // for this operation.
    auto roots = EntityActions::filterToRootEntities(scene, {child->getId()});

    ASSERT_EQ(roots.size(), 1u);
    EXPECT_EQ(roots[0], child->getId());
}

TEST(EntityActionsFilterRoots, MixedTreeKeepsSiblingAndPartialBranch_Ed3)
{
    Scene scene("Test");
    Entity* a = scene.createEntity("A");
    Entity* aChild = scene.createEntity("AChild");
    Entity* b = scene.createEntity("B");
    Entity* bChild = scene.createEntity("BChild");
    ASSERT_TRUE(scene.reparentEntity(aChild->getId(), a->getId()));
    ASSERT_TRUE(scene.reparentEntity(bChild->getId(), b->getId()));

    // Select A (parent) + AChild (descendant of A — drop) + BChild (B not
    // selected — keep). Result: {A, BChild}.
    auto roots = EntityActions::filterToRootEntities(scene,
        {a->getId(), aChild->getId(), bChild->getId()});

    ASSERT_EQ(roots.size(), 2u);
    EXPECT_EQ(roots[0], a->getId());
    EXPECT_EQ(roots[1], bChild->getId());
}

TEST(EntityActionsBuildDeleteCommand, EmptySelectionReturnsNullptr_Ed3)
{
    Scene scene("Test");
    auto cmd = EntityActions::buildDeleteCommand(scene, {});
    EXPECT_EQ(cmd, nullptr);
}

TEST(EntityActionsBuildDeleteCommand, ReturnsBareCommandForOneRoot_Ed3)
{
    // Even when the selection has multiple ids, if filter collapses to one
    // root (parent + descendants) the result should be a bare
    // DeleteEntityCommand, not a Composite of size 1. Description format
    // is `DeleteEntityCommand`'s own ("Delete '<name>'"), not Composite's.
    Scene scene("Test");
    Entity* parent = scene.createEntity("P");
    Entity* child = scene.createEntity("C");
    ASSERT_TRUE(scene.reparentEntity(child->getId(), parent->getId()));

    auto cmd = EntityActions::buildDeleteCommand(scene,
        {parent->getId(), child->getId()});
    ASSERT_NE(cmd, nullptr);
    EXPECT_EQ(cmd->getDescription(), "Delete 'P'");
}

TEST(EntityActionsBuildDeleteCommand, MultiDeleteUndoRestoresFullTree_Ed3)
{
    // The headline case the bug bites: parent + child both selected, the
    // pre-Ed3 path would issue two DeleteEntityCommands and the second
    // would target a freed id; undo couldn't restore the original parent-
    // child topology. With Ed3, only the parent is deleted, undo brings
    // back the whole subtree.
    Scene scene("Test");
    Entity* parent = scene.createEntity("Parent");
    Entity* child = scene.createEntity("Child");
    ASSERT_TRUE(scene.reparentEntity(child->getId(), parent->getId()));
    uint32_t pId = parent->getId();
    uint32_t cId = child->getId();

    CommandHistory history;
    auto cmd = EntityActions::buildDeleteCommand(scene, {pId, cId});
    ASSERT_NE(cmd, nullptr);
    history.execute(std::move(cmd));

    EXPECT_EQ(scene.findEntityById(pId), nullptr);
    EXPECT_EQ(scene.findEntityById(cId), nullptr);

    history.undo();
    Entity* restoredParent = scene.findEntityById(pId);
    Entity* restoredChild = scene.findEntityById(cId);
    ASSERT_NE(restoredParent, nullptr);
    ASSERT_NE(restoredChild, nullptr);
    // Topology preserved — Child is back under Parent, not at scene root.
    EXPECT_EQ(restoredChild->getParent(), restoredParent);
    EXPECT_EQ(restoredParent->getChildren().size(), 1u);
}

TEST(EntityActionsBuildDeleteCommand, TwoDisjointTreesProduceComposite_Ed3)
{
    Scene scene("Test");
    Entity* a = scene.createEntity("A");
    Entity* b = scene.createEntity("B");

    auto cmd = EntityActions::buildDeleteCommand(scene, {a->getId(), b->getId()});
    ASSERT_NE(cmd, nullptr);
    EXPECT_EQ(cmd->getDescription(), "Delete 2 entities");
}

TEST(EntityActionsNaming, HugeSuffixOnSiblingDoesNotThrow)
{
    Scene scene("naming");
    Entity* parent = scene.createEntity("Parent");
    scene.createEntity("Cube");
    Entity* sibling = scene.createEntity("Cube (99999999999)");
    scene.reparentEntity(sibling->getId(), parent->getId());

    std::string name;
    EXPECT_NO_THROW(name = EntityActions::generateDuplicateName("Cube", parent));
    EXPECT_FALSE(name.empty());
}

// ---------------------------------------------------------------------------
// 3D_E-0855 — grouping keeps the whole world transform
// ---------------------------------------------------------------------------

namespace
{

/// A rotated, scaled parent with one child under it, plus a plain sibling.
struct GroupFixture
{
    Scene scene{"Group"};
    Selection selection;
    Entity* child = nullptr;
    Entity* other = nullptr;

    GroupFixture()
    {
        Entity* parent = scene.createEntity("Parent");
        parent->transform.position = glm::vec3(5.0f, 1.0f, -2.0f);
        parent->transform.rotation = glm::vec3(0.0f, 90.0f, 0.0f);
        parent->transform.scale = glm::vec3(2.0f, 2.0f, 2.0f);
        child = parent->addChild(std::make_unique<Entity>("Child"));
        scene.registerEntityRecursive(child);
        child->transform.position = glm::vec3(1.0f, 0.0f, 0.0f);
        child->transform.rotation = glm::vec3(0.0f, 30.0f, 0.0f);
        child->transform.scale = glm::vec3(1.0f, 3.0f, 1.0f);
        other = scene.createEntity("Other");
        other->transform.position = glm::vec3(-4.0f, 0.0f, 6.0f);
        scene.update(0.0f);
    }
};

void expectMatrixNear(const glm::mat4& a, const glm::mat4& b)
{
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            EXPECT_NEAR(a[c][r], b[c][r], 1e-4f) << "column " << c << " row " << r;
        }
    }
}

/// Both entities are children of one "Group" entity.
void expectGrouped(Scene& scene, uint32_t first, uint32_t second)
{
    const Entity* group = scene.findEntityById(first)->getParent();
    ASSERT_NE(group, nullptr);
    EXPECT_EQ(group->getName(), "Group");
    EXPECT_EQ(scene.findEntityById(second)->getParent(), group);
}

}  // namespace

TEST(EntityActionsGroup, CommandKeepsWorldOrientationAndSize_0855)
{
    GroupFixture f;
    const glm::mat4 before = f.child->getWorldMatrix();

    GroupEntitiesCommand cmd(f.scene, f.selection,
                             {f.child->getId(), f.other->getId()});
    cmd.execute();
    f.scene.update(0.0f);

    expectGrouped(f.scene, f.child->getId(), f.other->getId());
    expectMatrixNear(f.child->getWorldMatrix(), before);
}

// 3D_E-1105: undo puts grouped siblings back in their old order when the
// selection lists them first to last.
TEST(EntityActionsGroup, UndoKeepsSiblingOrder_1105)
{
    Scene scene{"Order"};
    Selection selection;
    const uint32_t a = scene.createEntity("A")->getId();
    scene.createEntity("B");
    const uint32_t c = scene.createEntity("C")->getId();
    scene.createEntity("D");

    GroupEntitiesCommand cmd(scene, selection, {a, c});
    cmd.execute();
    expectGrouped(scene, a, c);
    cmd.undo();

    std::vector<std::string> names;
    for (const auto& e : scene.getRoot()->getChildren())
    {
        names.push_back(e->getName());
    }
    EXPECT_EQ(names, (std::vector<std::string>{"A", "B", "C", "D"}));
}

// 3D_E-1106: a child with a matrix override (an imported glTF node) keeps
// its world placement when grouped, and undo restores its matrix.
TEST(EntityActionsGroup, OverrideChildKeepsWorldPlacement_1106)
{
    GroupFixture f;
    const glm::mat4 imported = glm::translate(glm::mat4(1.0f), glm::vec3(0.5f, 2.0f, 0.0f))
                             * glm::rotate(glm::mat4(1.0f), 0.7f, glm::vec3(0.0f, 1.0f, 0.0f));
    f.child->transform.setLocalMatrix(imported);
    f.scene.update(0.0f);
    const glm::mat4 before = f.child->getWorldMatrix();

    GroupEntitiesCommand cmd(f.scene, f.selection,
                             {f.child->getId(), f.other->getId()});
    cmd.execute();
    f.scene.update(0.0f);
    expectGrouped(f.scene, f.child->getId(), f.other->getId());
    expectMatrixNear(f.child->getWorldMatrix(), before);

    cmd.undo();
    ASSERT_TRUE(f.child->transform.hasMatrixOverride());
    expectMatrixNear(f.child->transform.getLocalMatrix(), imported);

    cmd.execute();
    f.scene.update(0.0f);
    expectGrouped(f.scene, f.child->getId(), f.other->getId());
    expectMatrixNear(f.child->getWorldMatrix(), before);
}

TEST(EntityActionsGroup, UndoRestoresLocalTransformExactly_0855)
{
    GroupFixture f;
    const glm::vec3 pos = f.child->transform.position;
    const glm::vec3 rot = f.child->transform.rotation;
    const glm::vec3 scl = f.child->transform.scale;
    const Entity* oldParent = f.child->getParent();

    GroupEntitiesCommand cmd(f.scene, f.selection,
                             {f.child->getId(), f.other->getId()});
    cmd.execute();
    expectGrouped(f.scene, f.child->getId(), f.other->getId());
    cmd.undo();

    EXPECT_EQ(f.child->getParent(), oldParent);
    EXPECT_EQ(f.other->getParent(), f.scene.getRoot());
    EXPECT_EQ(f.child->transform.position, pos);
    EXPECT_EQ(f.child->transform.rotation, rot);
    EXPECT_EQ(f.child->transform.scale, scl);

    // Redo groups them again and keeps the world transform too.
    const glm::mat4 before = f.child->getWorldMatrix();
    cmd.execute();
    f.scene.update(0.0f);
    expectGrouped(f.scene, f.child->getId(), f.other->getId());
    expectMatrixNear(f.child->getWorldMatrix(), before);
}

TEST(EntityActionsGroup, DirectGroupKeepsWorldOrientationAndSize_0855)
{
    GroupFixture f;
    const glm::mat4 before = f.child->getWorldMatrix();
    f.selection.select(f.child->getId());
    f.selection.addToSelection(f.other->getId());

    ASSERT_NE(EntityActions::groupEntities(f.scene, f.selection), nullptr);
    f.scene.update(0.0f);
    expectGrouped(f.scene, f.child->getId(), f.other->getId());

    expectMatrixNear(f.child->getWorldMatrix(), before);
}

// ---------------------------------------------------------------------------
// 3D_E-1566: a gizmo drag changes only what the gizmo edits
// ---------------------------------------------------------------------------

namespace
{
Transform tiltedTransform(const glm::vec3& scale)
{
    Transform transform;
    transform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    transform.rotation = glm::vec3(30.0f, 40.0f, 0.0f);
    transform.scale = scale;
    return transform;
}
} // namespace

TEST(EntityActionsGizmo, AMoveKeepsRotationAndScale_1566)
{
    for (const glm::vec3& scale : {glm::vec3(1.0f), glm::vec3(1.0f, 2.0f, 3.0f),
                                   glm::vec3(1.0f, -2.0f, 1.0f), glm::vec3(-1.0f, -1.0f, -1.0f)})
    {
        Transform transform = tiltedTransform(scale);
        for (int frame = 0; frame < 50; ++frame)
        {
            glm::mat4 moved = transform.getLocalMatrix();
            moved[3].x += 0.1f;
            EntityActions::applyGizmoMatrix(transform, moved, EntityActions::GizmoEdit::MOVE);
        }
        EXPECT_NEAR(transform.position.x, 6.0f, 1e-4f);
        EXPECT_EQ(transform.rotation, glm::vec3(30.0f, 40.0f, 0.0f));
        EXPECT_EQ(transform.scale, scale);
    }
}

TEST(EntityActionsGizmo, ATurnAndAScaleKeepTheRest_1566)
{
    const glm::vec3 mirrored(1.0f, -2.0f, 1.0f);
    Transform transform = tiltedTransform(mirrored);
    const glm::mat4 turned =
        glm::rotate(glm::mat4(1.0f), 0.5f, glm::vec3(0.0f, 0.0f, 1.0f))
        * glm::mat4(glm::mat3(transform.getLocalMatrix()));
    EntityActions::applyGizmoMatrix(transform, turned, EntityActions::GizmoEdit::ROTATE);
    EXPECT_EQ(transform.position, glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_EQ(transform.scale, mirrored);
    glm::mat4 shown = transform.getLocalMatrix();
    shown[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    expectMatrixNear(shown, turned);

    transform = tiltedTransform(mirrored);
    const glm::mat4 larger =
        transform.getLocalMatrix() * glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, 3.0f, 1.0f));
    EntityActions::applyGizmoMatrix(transform, larger, EntityActions::GizmoEdit::SCALE);
    EXPECT_EQ(transform.rotation, glm::vec3(30.0f, 40.0f, 0.0f));
    EXPECT_NEAR(transform.scale.y, -6.0f, 1e-4f);
    EXPECT_NEAR(transform.scale.x, 1.0f, 1e-5f);
}

TEST(EntityActionsGizmo, AnImportedMatrixIsKeptBesidesTheMove_1566)
{
    Transform transform;
    glm::mat4 imported = tiltedTransform(glm::vec3(2.0f, 1.0f, 1.0f)).getLocalMatrix();
    transform.setLocalMatrix(imported);
    imported[3].y += 4.0f;
    EntityActions::applyGizmoMatrix(transform, imported, EntityActions::GizmoEdit::MOVE);
    EXPECT_FALSE(transform.hasMatrixOverride());
    expectMatrixNear(transform.getLocalMatrix(), imported);
}

// ---------------------------------------------------------------------------
// 3D_E-1569: actions on an object placed by a matrix (an imported model's node)
// ---------------------------------------------------------------------------

namespace
{
/// An object the way glTF import makes it: a matrix, and position, rotation and
/// scale fields that say nothing about it.
Entity* addImported(Scene& scene, const char* name, const glm::vec3& position)
{
    Entity* entity = scene.createEntity(name);
    entity->transform.setLocalMatrix(
        glm::translate(glm::mat4(1.0f), position)
        * glm::rotate(glm::mat4(1.0f), 0.7f, glm::vec3(0.0f, 1.0f, 0.0f)));
    return entity;
}
} // namespace

TEST(EntityActionsImported, PasteTransformIsOneUndoStep_1569)
{
    Scene scene("Imported");
    CommandHistory history;
    Entity* source = scene.createEntity("Source");
    source->transform = tiltedTransform(glm::vec3(2.0f));
    Entity* node = addImported(scene, "Node", glm::vec3(5.0f, 6.0f, 7.0f));
    const glm::mat4 imported = node->transform.getLocalMatrix();

    EntityActions::TransformClipboard clipboard;
    EntityActions::copyTransform(scene, source->getId(), clipboard);
    EntityActions::pasteTransform(scene, history, node->getId(), clipboard);
    expectMatrixNear(node->transform.getLocalMatrix(), source->transform.getLocalMatrix());
    EXPECT_TRUE(history.isDirty());
    ASSERT_TRUE(history.canUndo());

    history.undo();
    EXPECT_EQ(node->transform.getLocalMatrix(), imported);
    EXPECT_FALSE(history.isDirty());
    EXPECT_FALSE(history.canUndo());
    history.redo();
    expectMatrixNear(node->transform.getLocalMatrix(), source->transform.getLocalMatrix());

    // Copied from an imported node, it is the placement the user sees.
    history.undo();
    EntityActions::copyTransform(scene, node->getId(), clipboard);
    EntityActions::pasteTransform(scene, history, source->getId(), clipboard);
    expectMatrixNear(source->transform.getLocalMatrix(), imported);
}

TEST(EntityActionsImported, AlignAndDistributeMoveThem_1569)
{
    Scene scene("Imported");
    CommandHistory history;
    Selection selection;
    Entity* a = addImported(scene, "A", glm::vec3(2.0f, 1.0f, 0.0f));
    Entity* b = addImported(scene, "B", glm::vec3(3.0f, 5.0f, 0.0f));
    Entity* c = scene.createEntity("C");
    c->transform.position = glm::vec3(10.0f, 9.0f, 0.0f);
    const glm::mat4 before = b->transform.getLocalMatrix();
    selection.select(a->getId());
    selection.addToSelection(b->getId());
    selection.addToSelection(c->getId());
    const auto shown = [](const Entity* e) { return glm::vec3(e->transform.getLocalMatrix()[3]); };

    EntityActions::distributeEntities(scene, selection, history, EntityActions::AlignAxis::X);
    EXPECT_EQ(shown(a), glm::vec3(2.0f, 1.0f, 0.0f));
    EXPECT_EQ(shown(b), glm::vec3(6.0f, 5.0f, 0.0f));
    EXPECT_EQ(shown(c), glm::vec3(10.0f, 9.0f, 0.0f));
    EXPECT_EQ(glm::mat3(b->transform.getLocalMatrix()), glm::mat3(before)) << "it turned";
    history.undo();
    EXPECT_EQ(b->transform.getLocalMatrix(), before);

    EntityActions::alignEntities(scene, selection, history, EntityActions::AlignAxis::Y,
                                 EntityActions::AlignAnchor::MIN);
    EXPECT_EQ(shown(a).y, 1.0f);
    EXPECT_EQ(shown(b).y, 1.0f);
    EXPECT_EQ(shown(c).y, 1.0f);
    history.undo();
    EXPECT_EQ(b->transform.getLocalMatrix(), before);
    EXPECT_EQ(shown(c).y, 9.0f);
}

TEST(EntityActionsImported, ADuplicateStandsBesideTheOriginal_1569)
{
    Scene scene("Imported");
    Selection selection;
    const Entity* node = addImported(scene, "Node", glm::vec3(5.0f, 6.0f, 7.0f));
    const Entity* copy = EntityActions::duplicateEntity(scene, selection, node->getId());
    ASSERT_NE(copy, nullptr);
    glm::mat4 expected = node->transform.getLocalMatrix();
    expected[3].x += 0.5f;
    EXPECT_EQ(copy->transform.getLocalMatrix(), expected);
}
