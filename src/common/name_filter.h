#pragma once
#include "base.h"
#include <EASTL/vector.h>

struct NameFilter
{
	enum class Kind: u8
	{
		NONE = 0,
		ADJACENT = 1,
		ANY = 2,
		START = 3,
		WORD = 4
	};

	struct Node
	{
		wchar c = 0;
		i32 firstChild = 0;
		i32 childCount = 0;
		Kind kind = Kind::NONE;
	};

	eastl::vector<Node> nodes;
	i32 rootCount = 0;

	bool Load(const wchar* filePath);
	bool LoadFromText(const char* text, i32 size);
	bool Contains(const wchar* text, i32 len) const;
	i32 WordCount() const;
};
