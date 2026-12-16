#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vl {

class ProtoWriter {
public:
	void varint(uint32_t field, uint64_t value);
	void varintAlways(uint32_t field, uint64_t value);
	void bytes(uint32_t field, const void *data, size_t len);
	void string(uint32_t field, const std::string &s) { bytes(field, s.data(), s.size()); }
	void message(uint32_t field, const ProtoWriter &m) { bytes(field, m.mBuf.data(), m.mBuf.size()); }

	const std::vector<uint8_t> &data() const { return mBuf; }
 void reset() noexcept { mBuf.clear(); }
 void reserve(size_t n) { mBuf.reserve(n); }

private:
	void raw(uint64_t v);
	std::vector<uint8_t> mBuf;
};

struct ProtoField {
	uint32_t number = 0;
	uint32_t wireType = 0;
	uint64_t value = 0;
	const uint8_t *data = nullptr;
	size_t len = 0;
};

class ProtoReader {
public:
	ProtoReader(const uint8_t *data, size_t len) : mPtr(data), mEnd(data + len) {}
	bool next(ProtoField &f);

private:
	bool readVarint(uint64_t &v);
	const uint8_t *mPtr;
	const uint8_t *mEnd;
};

}
