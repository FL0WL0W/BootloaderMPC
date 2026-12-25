#ifndef SHA256_H
#define SHA256_H

#include <stddef.h>
#include <stdint.h>

namespace Kernel
{
	class SHA256 final
	{
	private:
		uint32_t _state[8];
		uint64_t _byteCount;
		uint8_t _buffer[64];
		size_t _bufferLength;

		void Transform(const volatile uint8_t* block);

	public:
		SHA256();
		void Reset();
		void Update(const volatile uint8_t* data, size_t length);
		void Final(uint8_t digest[32]);
	};
}

#endif
