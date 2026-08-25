#ifndef __NITRO_TCP_MESSAGE_CONNECTION_HPP
#define __NITRO_TCP_MESSAGE_CONNECTION_HPP

#include <cassert>
#include <deque>

#include <util/SharedBuffer.hpp>

#include "nitro/TCPSocket.hpp"
#include "nitro/Serialization.hpp"
#include "nitro/Timer.hpp"

namespace nitro {

using namespace util;

class TCPMessageConnection : public SharedObject {
public :
    typedef boost::intrusive_ptr<TCPMessageConnection> Pointer;

    typedef boost::function<void (const SystemError &error)> ErrorHandler;

    typedef boost::function<
        void (const ByteRange &bytes, const SharedObject::Pointer &owner)
    > ReadHandler;

    typedef boost::function<void ()> WriteCompleteHandler;

private :
    TCPSocket::Pointer socket_;
    bool closed_;

    ErrorHandler error_handler_;

    size_t read_buffer_size_;
    uint32_t max_message_size_;
    ReadHandler read_handler_;

    bool write_in_progress_;
    typedef std::pair<ByteRange, SharedObject::Pointer> WriteBuffer;
    std::deque<WriteBuffer> pending_writes_;
    WriteCompleteHandler write_complete_handler_;

    Timer::Pointer keepalive_timer_;
    uint32_t keepalive_time_seconds_;
    uint32_t keepalive_attempts_;
    uint32_t keepalive_max_attempts_;

public :
    TCPMessageConnection(
        const TCPSocket::Pointer &socket,
        const ErrorHandler &error_handler,
        const ReadHandler &read_handler
    )
        :
        socket_(socket),
        closed_(false),
        error_handler_(error_handler),
        read_buffer_size_(2048),
        max_message_size_(8 * 1024 * 1024),
        read_handler_(read_handler),
        write_in_progress_(false),
        keepalive_max_attempts_(2)
    {
        do_read();
    }

    void enable_keepalive(uint32_t keepalive_time_seconds) {
        if (keepalive_timer_) {
            keepalive_timer_->cancel();
            keepalive_timer_ = NULL;
        }
        keepalive_timer_ = new Timer(socket_->io_service());
        keepalive_time_seconds_ = keepalive_time_seconds;
        keepalive_timer_->expires_from_now(
            Timing::seconds(keepalive_time_seconds_)
        );
        keepalive_attempts_ = 0;
        keepalive_timer_->wait(boost::bind(
            &TCPMessageConnection::handle_keepalive_timer, this
        ));
    }

    void disable_keepalive() {
        if (keepalive_timer_) {
            keepalive_timer_->cancel();
            keepalive_timer_ = NULL;
        }
    }

    bool close(SystemError &error) {
        closed_ = true;
        bool result = socket_->close(error);
        clear_state();
        return result;
    }

    void close_ignoring_errors() {
        closed_ = true;
        socket_->close_ignoring_errors();
        clear_state();
    }

    //
    // this method assumes that 'bytes' is already
    // size prefixed
    //
    void write_message(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner
    ) {
        if (write_in_progress_) {
            pending_writes_.push_back(std::make_pair(bytes, owner));
            return;
        }
        write_in_progress_ = true;
        assert(pending_writes_.size() == 0);
        socket_->write(
            bytes, owner,
            boost::bind(&TCPMessageConnection::handle_write, this, _1)
        );
    }

    template <typename T>
    void write_message(const T &object) {
        size_t size = serialized_size(object);
        SharedBuffer::Pointer buffer = new SharedBuffer(size + 4);
        ByteRange output = buffer->bytes();
        uint32_t header = (uint32_t)size;
        serialize(output, header);
        serialize(output, object);
        write_message(buffer->bytes(), buffer);
    }

    void set_write_complete_handler(
        const WriteCompleteHandler &write_complete_handler
    ) {
        write_complete_handler_ = write_complete_handler;
    }

private :

    void clear_state() {
        error_handler_ = NULL;
        read_handler_ = NULL;
        pending_writes_.clear();
        write_complete_handler_ = NULL;

        disable_keepalive();
    }

    void do_read() {
        SharedBuffer::Pointer buffer = new SharedBuffer(read_buffer_size_);
        socket_->read_some(
            buffer->bytes(), buffer,
            boost::bind(
                &TCPMessageConnection::handle_read,
                this, _1, _2, buffer, (size_t)0
            )
        );
    }

    //
    // try to read one message from 'bytes' and process it.
    //
    // Return values:
    //    < 0: error occurred, 'bytes' not modified.
    //      0: no error, message consumed from 'bytes'.
    //    > 0: in sufficient bytes for full message, 'bytes' not modified.
    //         return value is the total required bytes.
    //
    int process_one_message(
        ByteRange &bytes,
        const SharedObject::Pointer &owner,
        SystemError &error
    ) {
        if (bytes.size() < 4)
            return 4;
        ByteRange input = bytes;
        uint32_t header;
        deserialize_assert(input, header);
        if (header == 0xFFFFFFFF) {
            // keep-alive request
            uint32_t response = 0xFFFFFFFE;
            SharedBuffer::Pointer response_buffer = new SharedBuffer(4);
            ByteRange output = response_buffer->bytes();
            serialize(output, response);
            assert(output.size() == 0);
            write_message(response_buffer->bytes(), response_buffer);
            bytes = input;
            return 0;
        }
        else if (header == 0xFFFFFFFE) {
            // keep-alive response
            bytes = input;
            return 0;
        }
        uint32_t size = header;
        if (size > max_message_size_) {
            error = SystemError::message_size();
            return -1;
        }
        if (input.size() < size) {
            int required_size = 4 + (int)size;
            return required_size;
        }
        ByteRange body = input.subrange_to(size);
        bytes = input.subrange_from(size);
        read_handler_(body, owner);
        return 0;
    }

    void handle_read(
        const SystemError &error,
        size_t size,
        const SharedBuffer::Pointer &buffer,
        size_t previous_size
    ) {
        if (error) {
            error_handler_(error);
            return;
        }
        if (size == 0) {
            error_handler_(SystemError::eof());
            return;
        }

        on_activity();

        size += previous_size;
        ByteRange bytes = buffer->bytes().subrange_to(size);
        size_t required_size = 0;
        while (true) {
            SystemError error;
            int result = process_one_message(bytes, buffer, error);
            if (result < 0) {
                error_handler_(error);
                return;
            }
            if (result > 0) {
                required_size = (size_t)result;
                break;
            }
            if (closed_)
                return;
        }
        size_t buffer_size = std::max(read_buffer_size_, required_size);
        assert(bytes.size() < buffer_size);
        SharedBuffer::Pointer new_buffer = new SharedBuffer(buffer_size);
        std::copy(bytes.begin(), bytes.end(), new_buffer->data());
        size_t existing_size = bytes.size();
        socket_->read_some(
            new_buffer->bytes().subrange_from(existing_size),
            new_buffer,
            boost::bind(
                &TCPMessageConnection::handle_read,
                this, _1, _2, new_buffer, existing_size
            )
        );
    }

    void handle_write(const SystemError &error) {
        if (error) {
            error_handler_(error);
            return;
        }
        assert(write_in_progress_);
        if (pending_writes_.size() > 0) {
            const WriteBuffer &wb = pending_writes_.front();
            const ByteRange &bytes = wb.first;
            const SharedObject::Pointer &owner = wb.second;
            socket_->write(
                bytes, owner,
                boost::bind(&TCPMessageConnection::handle_write, this, _1)
            );
            pending_writes_.pop_front();
        }
        else {
            write_in_progress_ = false;
            if (write_complete_handler_)
                write_complete_handler_();
        }
    }

    void handle_keepalive_timer() {
        assert(socket_);
        keepalive_timer_->expires_from_now(
            Timing::seconds(keepalive_time_seconds_)
        );
        keepalive_timer_->wait(boost::bind(
            &TCPMessageConnection::handle_keepalive_timer, this
        ));
        ++keepalive_attempts_;
        if (keepalive_attempts_ > keepalive_max_attempts_) {
            disable_keepalive();
            error_handler_(SystemError::timed_out());
            return;
        }
        SharedBuffer::Pointer buffer = new SharedBuffer(4);
        ByteRange output = buffer->bytes();
        uint32_t header = 0xFFFFFFFF;
        serialize(output, header);
        write_message(buffer->bytes(), buffer);
    }

    void on_activity() {
        if (keepalive_timer_) {
            keepalive_timer_->cancel();
            keepalive_timer_->expires_from_now(
                Timing::seconds(keepalive_time_seconds_)
            );
            keepalive_timer_->wait(boost::bind(
                &TCPMessageConnection::handle_keepalive_timer, this
            ));
            keepalive_attempts_ = 0;
        }
    }
};


} // namespace nitro

#endif
