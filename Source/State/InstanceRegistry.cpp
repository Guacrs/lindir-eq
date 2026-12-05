// Copyright (c) 2026 Guacrs
// SPDX-License-Identifier: GPL-3.0-or-later

#include "InstanceRegistry.h"

namespace lindir
{

InstanceRegistry& instanceRegistry()
{
    // Never destroyed, so an instance torn down during process exit can
    // still remove itself safely.
    static auto* registry = new InstanceRegistry();
    return *registry;
}

int InstanceRegistry::add()
{
    const std::lock_guard<std::mutex> guard(lock);
    Picture picture;
    picture.id = nextId++;
    picture.name = "Lindir EQ " + juce::String(picture.id);
    pictures.push_back(picture);
    return picture.id;
}

void InstanceRegistry::remove(int id)
{
    const std::lock_guard<std::mutex> guard(lock);
    pictures.erase(std::remove_if(pictures.begin(), pictures.end(), [id] (const Picture& p) { return p.id == id; }),
                   pictures.end());
}

void InstanceRegistry::publish(const Picture& picture)
{
    const std::lock_guard<std::mutex> guard(lock);

    for (auto& existing : pictures)
        if (existing.id == picture.id)
        {
            existing = picture;
            return;
        }
}

std::vector<InstanceRegistry::Picture> InstanceRegistry::others(int self) const
{
    const std::lock_guard<std::mutex> guard(lock);
    std::vector<Picture> result;

    for (const auto& picture : pictures)
        if (picture.id != self)
            result.push_back(picture);

    return result;
}

bool InstanceRegistry::find(int id, Picture& out) const
{
    const std::lock_guard<std::mutex> guard(lock);

    for (const auto& picture : pictures)
        if (picture.id == id)
        {
            out = picture;
            return true;
        }

    return false;
}

int InstanceRegistry::count() const
{
    const std::lock_guard<std::mutex> guard(lock);
    return static_cast<int>(pictures.size());
}

} // namespace lindir
