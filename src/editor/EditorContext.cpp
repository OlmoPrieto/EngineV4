#include "editor/EditorContext.h"

#include "ecs/ComponentReflection.h"
#include "scene/Transform.h"

#include <cstdio>
#include <cstring>

namespace editor
{

namespace
{

constexpr uint32_t kInvalidLocalIndex = 0xFFFFFFFFu;

struct SLocalChildLink
{
  uint32_t m_uFirstChild = kInvalidLocalIndex;
  uint32_t m_uLastChild = kInvalidLocalIndex;
  uint32_t m_uNextSibling = kInvalidLocalIndex;
  uint32_t m_uParentLocal = kInvalidLocalIndex;
  bool m_bHasTransform = false;
};

} // namespace

void SEntityName::SetName(const char* _szName) noexcept
{
  if (_szName == nullptr)
  {
    m_acName[0] = '\0';
    return;
  }

  std::size_t uLen = std::strlen(_szName);
  if (uLen >= kMaxNameLength)
  {
    uLen = kMaxNameLength - 1u;
  }
  if (uLen > 0u)
  {
    std::memcpy(m_acName, _szName, uLen);
  }
  m_acName[uLen] = '\0';
}

const char* SEntityName::GetName() const noexcept
{
  return m_acName;
}

bool SEntityName::IsEmpty() const noexcept
{
  return m_acName[0] == '\0';
}

void RegisterEditorComponents(ecs::CRegistry& _rRegistry)
{
  _rRegistry.RegisterComponent<SEntityName>(
      "EntityName",
      {
          ECS_FIELD(SEntityName, m_acName, ecs::EFieldType::FixedString),
      });
}

void CEditorState::SelectEntity(ecs::Entity _hEntity) noexcept
{
  m_hSelectedEntity = _hEntity;
}

void CEditorState::ClearSelection() noexcept
{
  m_hSelectedEntity = ecs::Entity::Invalid();
}

ecs::Entity CEditorState::GetSelectedEntity() const noexcept
{
  return m_hSelectedEntity;
}

bool CEditorState::HasSelection() const noexcept
{
  return m_hSelectedEntity.IsValid();
}

bool CEditorState::ValidateSelection(const ecs::CRegistry& _rRegistry) noexcept
{
  if (!m_hSelectedEntity.IsValid())
  {
    return false;
  }
  if (!_rRegistry.IsAlive(m_hSelectedEntity))
  {
    m_hSelectedEntity = ecs::Entity::Invalid();
    return false;
  }
  return true;
}

void BuildHierarchyNodes(const ecs::CRegistry& _rRegistry, std::vector<SHierarchyNode>& _rOutNodes)
{
  _rOutNodes.clear();

  std::vector<ecs::Entity> vctAlive;
  _rRegistry.GetAliveEntities(vctAlive);
  if (vctAlive.empty())
  {
    return;
  }

  const uint32_t uEntityCount = static_cast<uint32_t>(vctAlive.size());
  uint32_t uMaxSlot = 0u;
  for (const ecs::Entity hEntity : vctAlive)
  {
    if (hEntity.Index() > uMaxSlot)
    {
      uMaxSlot = hEntity.Index();
    }
  }

  std::vector<uint32_t> vctSlotToLocal(static_cast<size_t>(uMaxSlot) + 1u, kInvalidLocalIndex);
  for (uint32_t uIdx = 0u; uIdx < uEntityCount; ++uIdx)
  {
    vctSlotToLocal[vctAlive[uIdx].Index()] = uIdx;
  }

  std::vector<SLocalChildLink> vctLinks(uEntityCount);
  for (uint32_t uIdx = 0u; uIdx < uEntityCount; ++uIdx)
  {
    const ecs::Entity hEntity = vctAlive[uIdx];
    const scene::Transform* pTr = _rRegistry.TryGet<scene::Transform>(hEntity);
    if (pTr == nullptr)
    {
      continue;
    }

    vctLinks[uIdx].m_bHasTransform = true;
    const ecs::Entity hParent = pTr->m_hParent;
    if (!hParent.IsValid() || hParent == hEntity)
    {
      continue;
    }

    const uint32_t uParentSlot = hParent.Index();
    if (uParentSlot > uMaxSlot)
    {
      continue;
    }

    const uint32_t uParentLocal = vctSlotToLocal[uParentSlot];
    if (uParentLocal == kInvalidLocalIndex || vctAlive[uParentLocal] != hParent)
    {
      continue;
    }

    if (!_rRegistry.Has<scene::Transform>(hParent))
    {
      continue;
    }

    vctLinks[uIdx].m_uParentLocal = uParentLocal;
    SLocalChildLink& rParentLink = vctLinks[uParentLocal];
    if (rParentLink.m_uFirstChild == kInvalidLocalIndex)
    {
      rParentLink.m_uFirstChild = uIdx;
      rParentLink.m_uLastChild = uIdx;
    }
    else
    {
      vctLinks[rParentLink.m_uLastChild].m_uNextSibling = uIdx;
      rParentLink.m_uLastChild = uIdx;
    }
  }

  _rOutNodes.reserve(uEntityCount);
  std::vector<uint8_t> vctVisited(uEntityCount, 0u);

  struct SStackItem
  {
    uint32_t m_uLocalIndex = 0u;
    uint16_t m_uDepth = 0u;
  };
  std::vector<SStackItem> vctStack;
  vctStack.reserve(64u);

  auto fnTraverseFromRoot = [&](uint32_t _uRootLocal) {
    vctStack.clear();
    vctStack.push_back({ _uRootLocal, 0u });

    while (!vctStack.empty())
    {
      const SStackItem oItem = vctStack.back();
      vctStack.pop_back();

      if (vctVisited[oItem.m_uLocalIndex] != 0u)
      {
        continue;
      }
      vctVisited[oItem.m_uLocalIndex] = 1u;

      const SLocalChildLink& rLink = vctLinks[oItem.m_uLocalIndex];
      SHierarchyNode oNode{};
      oNode.m_hEntity = vctAlive[oItem.m_uLocalIndex];
      oNode.m_hParent = (rLink.m_uParentLocal != kInvalidLocalIndex)
                            ? vctAlive[rLink.m_uParentLocal]
                            : ecs::Entity::Invalid();
      oNode.m_uDepth = oItem.m_uDepth;
      oNode.m_bHasChildren = (rLink.m_uFirstChild != kInvalidLocalIndex);
      oNode.m_bHasTransform = rLink.m_bHasTransform;
      _rOutNodes.push_back(oNode);

      // Push children in reverse sibling order so LIFO stack pops them in original order.
      const size_t uChildStart = vctStack.size();
      uint32_t uChild = rLink.m_uFirstChild;
      uint32_t uGuard = 0u;
      const uint16_t uChildDepth = static_cast<uint16_t>(oItem.m_uDepth + 1u);
      while (uChild != kInvalidLocalIndex && uGuard < uEntityCount)
      {
        ++uGuard;
        if (vctVisited[uChild] == 0u)
        {
          vctStack.push_back({ uChild, uChildDepth });
        }
        uChild = vctLinks[uChild].m_uNextSibling;
      }

      // Reverse the newly pushed slice to preserve deterministic child ordering.
      size_t uLeft = uChildStart;
      size_t uRight = vctStack.size();
      while (uLeft + 1u < uRight)
      {
        --uRight;
        const SStackItem oTmp = vctStack[uLeft];
        vctStack[uLeft] = vctStack[uRight];
        vctStack[uRight] = oTmp;
        ++uLeft;
      }
    }
  };

  // First emit all true root entities (no alive parent).
  for (uint32_t uIdx = 0u; uIdx < uEntityCount; ++uIdx)
  {
    if (vctLinks[uIdx].m_uParentLocal == kInvalidLocalIndex && vctVisited[uIdx] == 0u)
    {
      fnTraverseFromRoot(uIdx);
    }
  }

  // Fallback for any entities caught in a malformed cycle so no alive entity is ever lost.
  for (uint32_t uIdx = 0u; uIdx < uEntityCount; ++uIdx)
  {
    if (vctVisited[uIdx] == 0u)
    {
      fnTraverseFromRoot(uIdx);
    }
  }
}

std::string FormatEntityLabel(const ecs::CRegistry& _rRegistry, ecs::Entity _hEntity)
{
  if (!_hEntity.IsValid())
  {
    return "None";
  }

  const SEntityName* pName = _rRegistry.TryGet<SEntityName>(_hEntity);
  if (pName != nullptr && !pName->IsEmpty())
  {
    return std::string(pName->GetName());
  }

  char acBuffer[48];
  std::snprintf(acBuffer, sizeof(acBuffer), "Entity #%u", _hEntity.Index());
  return std::string(acBuffer);
}

ecs::Entity CreateSceneEntity(
    ecs::CRegistry& _rRegistry,
    const char* _szName,
    ecs::Entity _hParent)
{
  const ecs::Entity hEntity = _rRegistry.CreateEntity();
  if (!hEntity.IsValid())
  {
    return hEntity;
  }

  _rRegistry.Emplace<scene::Transform>(hEntity);

  SEntityName oName{};
  if (_szName != nullptr && _szName[0] != '\0')
  {
    oName.SetName(_szName);
  }
  else
  {
    char acDefault[48];
    std::snprintf(acDefault, sizeof(acDefault), "Entity #%u", hEntity.Index());
    oName.SetName(acDefault);
  }
  _rRegistry.Emplace<SEntityName>(hEntity, oName);

  if (_hParent.IsValid() && _rRegistry.IsAlive(_hParent) && _rRegistry.Has<scene::Transform>(_hParent))
  {
    scene::CTransformHierarchy::SetParent(_rRegistry, hEntity, _hParent, false);
  }

  return hEntity;
}

bool RenameEntity(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, const char* _szNewName)
{
  if (!_rRegistry.IsAlive(_hEntity))
  {
    return false;
  }

  SEntityName oName{};
  oName.SetName(_szNewName);
  _rRegistry.AddOrReplace<SEntityName>(_hEntity, oName);
  return true;
}

bool DestroyEntityRecursive(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity)
{
  if (!_rRegistry.IsAlive(_hEntity))
  {
    return false;
  }

  std::vector<SHierarchyNode> vctNodes;
  BuildHierarchyNodes(_rRegistry, vctNodes);

  // Collect _hEntity and all descendants in its DFS subtree.
  std::vector<ecs::Entity> vctToDestroy;
  bool bInSubtree = false;
  uint16_t uRootDepth = 0u;
  for (const SHierarchyNode& rNode : vctNodes)
  {
    if (!bInSubtree)
    {
      if (rNode.m_hEntity == _hEntity)
      {
        bInSubtree = true;
        uRootDepth = rNode.m_uDepth;
        vctToDestroy.push_back(rNode.m_hEntity);
      }
    }
    else
    {
      if (rNode.m_uDepth <= uRootDepth)
      {
        break;
      }
      vctToDestroy.push_back(rNode.m_hEntity);
    }
  }

  if (_rRegistry.Has<scene::Transform>(_hEntity))
  {
    scene::CTransformHierarchy::DetachFromParent(_rRegistry, _hEntity, false);
  }

  // Destroy children bottom-up before parent.
  for (size_t uRev = vctToDestroy.size(); uRev > 0u; --uRev)
  {
    _rRegistry.DestroyEntity(vctToDestroy[uRev - 1u]);
  }

  return true;
}

} // namespace editor
