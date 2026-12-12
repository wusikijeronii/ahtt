#pragma once

#include <acul/io/fs/file.hpp>
#include <acul/io/path.hpp>
#include <acul/log.hpp>
#include "parser.hpp"

namespace ahtt
{
    inline void load_template(const acul::path &path, parser &p, io_info &io)
    {
        LOG_INFO("loading template file: %s", path.str().c_str());
        acul::vector<char> file_buffer;
        if (!acul::fs::read_binary(path.str(), file_buffer))
            throw acul::runtime_error(acul::format("failed to read template file: %s", path.str().c_str()));

        acul::string_view_pool<char> pool;
        pool.reserve(file_buffer.size() / 15);
        acul::fill_line_buffer(file_buffer.data(), file_buffer.size(), pool);
        io.emplace_back(path, file_buffer.size());

        p.ts = ahtt::lex_with_indents(pool);
        p.parse();
    }

    class linker
    {
    public:
        linker(parser &p) : _template(p) {}

        void link(const acul::path &base_path, io_info &io);

    private:
        parser &_template;
    };
} // namespace ahtt
