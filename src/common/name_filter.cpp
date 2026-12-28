#include "name_filter.h"
#include "utils.h"
#include <EAStdC/EAString.h>
#include <EAStdC/EASprintf.h>

static wchar FoldLetter(wchar c)
{
	if(c >= L'A' && c <= L'Z') return (wchar)(c - L'A' + L'a');
	return c;
}

bool NameFilter::LoadFromText(const char* text, i32 size)
{
	nodes.clear();
	rootCount = 0;

	const char* cur = text;
	const char* end = text + size;
	while(cur < end) {
		const char* lineEnd = cur;
		while(lineEnd < end && *lineEnd != '\n') lineEnd++;
		eastl::fixed_string<char,64,true> line(cur, lineEnd);
		cur = lineEnd < end ? lineEnd + 1 : end;
		while(!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
		if(line.empty()) continue;

		u32 c = 0;
		i32 firstChild = 0;
		i32 childCount = 0;
		char kind[16] = {};
		if(EA::StdC::Sscanf(line.data(), "%u %d %d %15s", &c, &firstChild, &childCount, kind) != 4 || c == 0 || c > 0xFFFF || firstChild < 0 || childCount < 0) {
			LOG("ERROR(NameFilter): bad line %d '%s'", (i32)nodes.size() + 1, line.data());
			return false;
		}
		Node node;
		if(EA::StdC::Strcmp(kind, "NONE") == 0) node.kind = Kind::NONE;
		else if(EA::StdC::Strcmp(kind, "ADJACENT") == 0) node.kind = Kind::ADJACENT;
		else if(EA::StdC::Strcmp(kind, "ANY") == 0) node.kind = Kind::ANY;
		else if(EA::StdC::Strcmp(kind, "START") == 0) node.kind = Kind::START;
		else if(EA::StdC::Strcmp(kind, "WORD") == 0) node.kind = Kind::WORD;
		else {
			LOG("ERROR(NameFilter): bad node kind '%s' on line %d", kind, (i32)nodes.size() + 1);
			return false;
		}
		node.c = (wchar)c;
		node.firstChild = firstChild;
		node.childCount = childCount;
		nodes.push_back(node);
	}

	rootCount = (i32)nodes.size();
	foreach_const(it, nodes) {
		if(it->childCount > 0 && it->firstChild < rootCount) rootCount = it->firstChild;
	}
	for(i32 i = 0; i < (i32)nodes.size(); i++) {
		const Node& node = nodes[i];
		if(node.childCount > 0 && (node.firstChild <= i || node.firstChild + node.childCount > (i32)nodes.size())) {
			LOG("ERROR(NameFilter): node %d points outside the list (first=%d count=%d)", i, node.firstChild, node.childCount);
			return false;
		}
	}
	return rootCount > 0;
}

bool NameFilter::Load(const wchar* filePath)
{
	i32 fileSize;
	u8* fileData = FileOpenAndReadAll(filePath, &fileSize);
	if(!fileData) {
		LOG("ERROR(NameFilter): failed to open '%ls'", filePath);
		return false;
	}
	defer(memFree(fileData));
	return LoadFromText((const char*)fileData, fileSize);
}

bool NameFilter::Contains(const wchar* text, i32 len) const
{
	for(i32 start = 0; start < len; start++) {
		if(text[start] == L' ') continue;
		const bool atWordStart = start == 0 || text[start - 1] == L' ';
		bool spaceInside = false;
		i32 first = 0;
		i32 count = rootCount;
		for(i32 i = start; i < len && count > 0; i++) {
			if(text[i] == L' ') {
				spaceInside = true;
				continue;
			}
			const wchar c = FoldLetter(text[i]);
			const Node* next = nullptr;
			for(i32 n = first; n < first + count; n++) {
				if(nodes[n].c == c) {
					next = &nodes[n];
					break;
				}
			}
			if(!next) break;

			const bool atWordEnd = i + 1 == len || text[i + 1] == L' ';
			switch(next->kind) {
				case Kind::NONE: break;
				case Kind::ANY: return true;
				case Kind::ADJACENT: if(!spaceInside) return true; break;
				case Kind::START: if(atWordStart && !spaceInside) return true; break;
				case Kind::WORD: if(atWordStart && atWordEnd && !spaceInside) return true; break;
			}
			first = next->firstChild;
			count = next->childCount;
		}
	}
	return false;
}

i32 NameFilter::WordCount() const
{
	i32 count = 0;
	foreach_const(it, nodes) {
		if(it->kind != Kind::NONE) count++;
	}
	return count;
}
