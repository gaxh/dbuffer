#ifndef __DBUFFER_H__
#define __DBUFFER_H__

#include <stddef.h>

#include <atomic>

static constexpr size_t NextPowerOf2(size_t v) {
    size_t r = 1;
    while(r < v) {
        r = r << 1;
    }
    return r;
}

template<typename Element, size_t BufferSize = 2, size_t RealBufferSize = NextPowerOf2(BufferSize)>
class DBufferStorage {
public:

    template<typename F, typename ... Args> // F(const Element &, Args...)
    void Read(F f, Args && ... args) {
        int next_read_id = m_next_read_id.load(std::memory_order_acquire);

        for(int read_id = next_read_id; ; read_id = (read_id - 1 + RealBufferSize) % RealBufferSize) {
            AlignedElement *ae = &m_buffer[read_id];

            int old_rw_ref = ae->rw_ref.load(std::memory_order_acquire);

            if(old_rw_ref < 0) {
                // slot is writing
                continue;
            }

            if( !ae->rw_ref.compare_exchange_strong(old_rw_ref, old_rw_ref + 1, std::memory_order_acq_rel, std::memory_order_relaxed) ) {
                continue;
            }

            f((const Element &)ae->e, std::forward<Args>(args) ...);

            ae->rw_ref.fetch_sub(1, std::memory_order_release);
            break;
        }
    }

    template<typename F, typename ... Args> // F(Element *, Args...)
    void Write(F f, Args && ... args) {
        int next_read_id = m_next_read_id.load(std::memory_order_acquire);

        for(int write_id = (next_read_id + 1) % RealBufferSize ; ; write_id = (write_id + 1) % RealBufferSize) {
            AlignedElement *ae = &m_buffer[write_id];

            int old_rw_ref = ae->rw_ref.load(std::memory_order_acquire);

            if(old_rw_ref != 0) {
                // slot is reading or writing
                continue;
            }

            if( !ae->rw_ref.compare_exchange_strong(old_rw_ref, -1, std::memory_order_acq_rel, std::memory_order_relaxed) ) {
                continue;
            }

            f(&ae->e, std::forward<Args>(args) ...);

            m_next_read_id.store(write_id, std::memory_order_release);
            ae->rw_ref.store(0, std::memory_order_release);
            break;
        }
    }

private:
    static constexpr size_t s_alignment_size = alignof(Element) >= 64 ? alignof(Element) : 64;
    struct AlignedElement {
        alignas(s_alignment_size) Element e; // WARNING: they are constructed objects
        std::atomic<int> rw_ref; // -1: writing, 0: none, >0: reading (reading count)
    };
    AlignedElement m_buffer[RealBufferSize];
    alignas(64) std::atomic<int> m_next_read_id = ATOMIC_VAR_INIT(0);
};

//* compile test
#include <string>

void Test() {

    DBufferStorage<std::string, 5> dbuffer;
    int arg = 1;

    dbuffer.Read( [](const std::string &x, int y) {

    }, arg );

    dbuffer.Write( [](std::string *x, int y) {

    }, arg);

}
// */

#endif
