/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_DFO_POSE_BATCH_H
#define DF3_RENDER_VULKAN_TR_DFO_POSE_BATCH_H

// JOB-02: Parallel DFO skeleton pose evaluation across independent entity
// instances using df3Jobs (src/core/jobs.h).

#include "core/jobs.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace df3::dfo_jobs
{

// Strips nulls and removes duplicate instance pointers in-place so no two
// worker threads ever mutate the same DFO instance concurrently.
template <typename T>
inline size_t DeduplicateInstances(std::vector<T*>& items)
{
	items.erase(std::remove(items.begin(), items.end(), nullptr), items.end());
	std::sort(items.begin(), items.end());
	items.erase(std::unique(items.begin(), items.end()), items.end());
	return items.size();
}

// Evaluates evalFn(item) over deduplicated items using df3Jobs when at least
// two unique instances and at least one worker thread exist; falls back to
// inline evaluation otherwise. Returns the number of unique items evaluated.
template <typename T, typename Fn>
inline size_t DispatchPoseBatch(std::vector<T*>& items, Fn&& evalFn)
{
	const size_t count = DeduplicateInstances(items);
	if (count == 0)
		return 0;

	if (count >= 2 && df3Jobs::WorkerCount() > 0)
	{
		struct Ctx
		{
			T* const* ptrs;
			Fn* fn;
		};
		Ctx ctx{ items.data(), &evalFn };
		df3Jobs::Counter counter;
		df3Jobs::Dispatch(
			[](void* user, unsigned index) noexcept
			{
				auto* c = static_cast<Ctx*>(user);
				(*c->fn)(c->ptrs[index]);
			},
			&ctx,
			static_cast<unsigned>(count),
			1u,
			&counter);
		df3Jobs::Wait(&counter);
		return count;
	}

	for (size_t i = 0; i < count; ++i)
		evalFn(items[i]);
	return count;
}

} // namespace df3::dfo_jobs

#endif // DF3_RENDER_VULKAN_TR_DFO_POSE_BATCH_H
