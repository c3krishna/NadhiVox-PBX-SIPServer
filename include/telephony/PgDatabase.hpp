/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// PgDatabase.hpp -- PostgreSQL access for SIPGW, built for a SINGLE-THREADED
// event loop.
//
// WHY THIS IS NOT JUST PQexec:
//   sipgw_app runs one OS thread driving io->run(). A synchronous libpq call
//   blocks that thread, which stalls SIP signalling AND every in-progress RTP
//   relay for the duration of the query. At 20ms packetisation a 100ms query
//   drops five RTP packets on every concurrent call.
//
//   So there are exactly two modes here, and the rule is enforced by which
//   method you call:
//
//     exec_sync()  -- blocking. STARTUP AND SHUTDOWN ONLY. Never from a
//                     callback that runs on the event loop.
//     exec_async() -- queued, non-blocking, drained via the io_context by
//                     registering PQsocket() with a posix::stream_descriptor.
//                     Safe from the call path.
//
// No threads are added. The async path is real libpq async I/O
// (PQsendQuery / PQconsumeInput / PQisBusy / PQgetResult), driven by the
// same reactor that drives SIP and RTP.

#ifndef __SIPGW_PG_DATABASE_HPP
#define __SIPGW_PG_DATABASE_HPP

#include <string>
#include <vector>
#include <deque>
#include <iostream>
#include <cstdlib>
#include <libpq-fe.h>
#include <boost/bind.hpp>
#include <boost/function.hpp>
#include <boost/asio/posix/stream_descriptor.hpp>
#include <nitro/IOService.hpp>

namespace sipgw {

using namespace nitro;

// ---------------------------------------------------------------------
// Result of a query: rows of text columns. Deliberately simple -- the
// PBX reads small config tables, not analytics.
// ---------------------------------------------------------------------
class PgResult {
public:
    PgResult() : ok_(false), rows_(0), cols_(0) {}

    bool ok() const { return ok_; }
    int rows() const { return rows_; }
    int cols() const { return cols_; }
    const std::string &error() const { return error_; }

    const std::string &at(int row, int col) const {
        static const std::string empty;
        size_t idx = (size_t)row * (size_t)cols_ + (size_t)col;
        return idx < cells_.size() ? cells_[idx] : empty;
    }

    // Column-name lookup. Returns "" when the column is absent, so a
    // schema drift shows up as an empty value rather than a crash.
    const std::string &get(int row, const char *name) const {
        static const std::string empty;
        for (size_t c = 0; c < col_names_.size(); ++c)
            if (col_names_[c] == name)
                return at(row, (int)c);
        return empty;
    }

    bool get_bool(int row, const char *name) const {
        const std::string &v = get(row, name);
        return v == "t" || v == "true" || v == "1";
    }
    long get_long(int row, const char *name) const {
        const std::string &v = get(row, name);
        return v.empty() ? 0L : strtol(v.c_str(), NULL, 10);
    }

    void load_from(PGresult *r) {
        cells_.clear();
        col_names_.clear();
        if (!r) { ok_ = false; error_ = "null result"; return; }
        ExecStatusType st = PQresultStatus(r);
        if (st != PGRES_TUPLES_OK && st != PGRES_COMMAND_OK) {
            ok_ = false;
            error_ = PQresultErrorMessage(r) ? PQresultErrorMessage(r) : "query failed";
            return;
        }
        rows_ = PQntuples(r);
        cols_ = PQnfields(r);
        for (int c = 0; c < cols_; ++c)
            col_names_.push_back(PQfname(r, c) ? PQfname(r, c) : "");
        cells_.reserve((size_t)rows_ * (size_t)cols_);
        for (int i = 0; i < rows_; ++i)
            for (int c = 0; c < cols_; ++c)
                cells_.push_back(PQgetisnull(r, i, c)
                                 ? std::string()
                                 : std::string(PQgetvalue(r, i, c)));
        ok_ = true;
    }

private:
    bool ok_;
    int rows_, cols_;
    std::string error_;
    std::vector<std::string> col_names_;
    std::vector<std::string> cells_;
};

// ---------------------------------------------------------------------
// PgDatabase
// ---------------------------------------------------------------------
class PgDatabase {
public:
    typedef boost::function<void(const PgResult &)> ResultHandler;

    PgDatabase(const IOService::Pointer &io)
        : io_(io), conn_(NULL), sock_(NULL), busy_(false),
          watching_(false), connected_(false) {}

    ~PgDatabase() { close(); }

    // Blocking connect. Startup only.
    bool connect(const std::string &conninfo, std::string &err) {
        close();
        conninfo_ = conninfo;
        conn_ = PQconnectdb(conninfo.c_str());
        if (!conn_ || PQstatus(conn_) != CONNECTION_OK) {
            err = conn_ ? PQerrorMessage(conn_) : "PQconnectdb returned null";
            if (conn_) { PQfinish(conn_); conn_ = NULL; }
            return false;
        }
        // Required for the async path: PQsendQuery must not block on write.
        if (PQsetnonblocking(conn_, 1) != 0) {
            err = "PQsetnonblocking failed";
            PQfinish(conn_); conn_ = NULL;
            return false;
        }
        connected_ = true;
        return true;
    }

    bool connected() const { return connected_; }

    void close() {
        if (sock_) {
            boost::system::error_code ig;
            sock_->cancel(ig);
            // Detach before destruction: the descriptor is owned by libpq,
            // and letting asio close() it would rip the fd out from under
            // PQfinish().
            sock_->release();
            delete sock_;
            sock_ = NULL;
        }
        watching_ = false;
        if (conn_) { PQfinish(conn_); conn_ = NULL; }
        connected_ = false;
        busy_ = false;
        queue_.clear();
    }

    // -----------------------------------------------------------------
    // Blocking query. STARTUP/SHUTDOWN ONLY -- see file header.
    // -----------------------------------------------------------------
    PgResult exec_sync(const std::string &sql) {
        PgResult out;
        if (!conn_) return out;
        // Temporarily restore blocking mode so PQexec behaves.
        PQsetnonblocking(conn_, 0);
        PGresult *r = PQexec(conn_, sql.c_str());
        out.load_from(r);
        if (r) PQclear(r);
        PQsetnonblocking(conn_, 1);
        return out;
    }

    // -----------------------------------------------------------------
    // Non-blocking query. Safe from the call path.
    // handler may be empty for fire-and-forget writes.
    // -----------------------------------------------------------------
    void exec_async(const std::string &sql, const ResultHandler &handler = ResultHandler()) {
        if (!conn_) {
            if (handler) handler(PgResult());
            return;
        }
        queue_.push_back(std::make_pair(sql, handler));
        pump();
    }

    size_t pending() const { return queue_.size() + (busy_ ? 1 : 0); }

    // Escape a value for safe inline SQL. Used for the few statements
    // built as text; parameterised queries are preferred where the shape
    // is fixed.
    std::string quote(const std::string &v) const {
        if (!conn_) return "''";
        std::vector<char> buf(v.size() * 2 + 3);
        int err = 0;
        size_t n = PQescapeStringConn(conn_, &buf[0], v.data(), v.size(), &err);
        if (err) return "''";
        return std::string("'") + std::string(&buf[0], n) + "'";
    }

private:
    typedef std::pair<std::string, ResultHandler> QueueItem;

    void pump() {
        if (busy_ || queue_.empty() || !conn_) return;
        QueueItem item = queue_.front();
        queue_.pop_front();
        current_handler_ = item.second;

        if (PQsendQuery(conn_, item.first.c_str()) != 1) {
            std::cerr << "\n[PG] PQsendQuery failed: "
                      << (PQerrorMessage(conn_) ? PQerrorMessage(conn_) : "")
                      << std::flush;
            PgResult empty;
            if (current_handler_) current_handler_(empty);
            current_handler_ = ResultHandler();
            // Keep draining rather than wedging the queue on one bad statement.
            pump();
            return;
        }
        busy_ = true;
        // Flush any buffered output before waiting for readability.
        flush_then_wait();
    }

    void flush_then_wait() {
        int f = PQflush(conn_);
        if (f < 0) { finish_current(); return; }
        ensure_socket();
        if (!sock_) { finish_current(); return; }
        if (f > 0) {
            sock_->async_write_some(
                boost::asio::null_buffers(),
                boost::bind(&PgDatabase::on_writable, this,
                            boost::asio::placeholders::error));
        } else {
            wait_readable();
        }
    }

    void on_writable(const boost::system::error_code &ec) {
        if (ec) { finish_current(); return; }
        flush_then_wait();
    }

    void ensure_socket() {
        if (sock_) return;
        int fd = PQsocket(conn_);
        if (fd < 0) return;
        boost::system::error_code ec;
        sock_ = new boost::asio::posix::stream_descriptor(io_->inner());
        sock_->assign(fd, ec);
        if (ec) { delete sock_; sock_ = NULL; }
    }

    void wait_readable() {
        ensure_socket();
        if (!sock_) { finish_current(); return; }
        watching_ = true;
        sock_->async_read_some(
            boost::asio::null_buffers(),
            boost::bind(&PgDatabase::on_readable, this,
                        boost::asio::placeholders::error));
    }

    void on_readable(const boost::system::error_code &ec) {
        watching_ = false;
        if (ec || !conn_) { finish_current(); return; }

        if (PQconsumeInput(conn_) != 1) {
            std::cerr << "\n[PG] PQconsumeInput: "
                      << (PQerrorMessage(conn_) ? PQerrorMessage(conn_) : "")
                      << std::flush;
            finish_current();
            return;
        }
        if (PQisBusy(conn_)) {
            // Partial result: more bytes still on the wire.
            wait_readable();
            return;
        }

        // Drain every result for this query (libpq requires reading until
        // PQgetResult returns NULL before the connection accepts another).
        PgResult out;
        bool got = false;
        while (PGresult *r = PQgetResult(conn_)) {
            if (!got) { out.load_from(r); got = true; }
            PQclear(r);
        }
        ResultHandler h = current_handler_;
        current_handler_ = ResultHandler();
        busy_ = false;
        if (h) h(out);
        pump();
    }

    void finish_current() {
        ResultHandler h = current_handler_;
        current_handler_ = ResultHandler();
        busy_ = false;
        if (h) h(PgResult());
        pump();
    }

    IOService::Pointer io_;
    PGconn *conn_;
    boost::asio::posix::stream_descriptor *sock_;
    std::string conninfo_;
    std::deque<QueueItem> queue_;
    ResultHandler current_handler_;
    bool busy_;
    bool watching_;
    bool connected_;
};

} // namespace sipgw

#endif // __SIPGW_PG_DATABASE_HPP
