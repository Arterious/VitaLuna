#include "proto.h"

namespace vl {

void ProtoWriter::raw(uint64_t v) {
	while (v >= 0x80) {
		mBuf.push_back(uint8_t(v | 0x80));
		v >>= 7;
	}
	mBuf.push_back(uint8_t(v));
}

void ProtoWriter::varint(uint32_t field, uint64_t value) {
	if (value != 0)
		varintAlways(field, value);
}

void ProtoWriter::varintAlways(uint32_t field, uint64_t value) {
	raw(uint64_t(field) << 3);
	raw(value);
}

void ProtoWriter::bytes(uint32_t field, const void *data, size_t len) {
	raw((uint64_t(field) << 3) | 2);
	raw(len);
	const uint8_t *p = static_cast<const uint8_t *>(data);
	if (len) mBuf.insert(mBuf.end(), p, p + len);
}

bool ProtoReader::readVarint(uint64_t &v) {
	v = 0;
	for (int shift = 0; shift < 64 && mPtr < mEnd; shift += 7) {
		uint8_t b = *mPtr++;
		if (shift == 63 && b > 1) return false;
		v |= uint64_t(b & 0x7f) << shift;
		if (!(b & 0x80))
			return true;
	}
	return false;
}

bool ProtoReader::next(ProtoField &f) {
	if (mPtr >= mEnd)
		return false;
	uint64_t key;
	if (!readVarint(key) || (key >> 3) == 0 || (key >> 3) > 0x1fffffffULL)
		return false;
	f.number = uint32_t(key >> 3);
	f.wireType = uint32_t(key & 7);
	f.data = nullptr;
	f.len = 0;
	f.value = 0;
	switch (f.wireType) {
	case 0:
		return readVarint(f.value);
	case 1:
		if (mEnd - mPtr < 8)
			return false;
		f.data = mPtr;
		mPtr += 8;
		return true;
	case 2: {
		uint64_t len;
		if (!readVarint(len) || uint64_t(mEnd - mPtr) < len)
			return false;
		f.data = mPtr;
		f.len = size_t(len);
		mPtr += len;
		return true;
	}
	case 5:
		if (mEnd - mPtr < 4)
			return false;
		f.data = mPtr;
		mPtr += 4;
		return true;
	default:
		return false;
	}
}

}
