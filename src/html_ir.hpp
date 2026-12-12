#pragma once

#include <acul/memory/unique_ptr.hpp>
#include <acul/string/string_view.hpp>
#include <acul/vector.hpp>

namespace ahtt
{
    struct html_segment
    {
        enum kind
        {
            literal,
            expr
        } kind;
        acul::string_view sv;
    };

    struct html_value
    {
        acul::vector<html_segment> segs;
        bool empty() const { return segs.empty(); }
        bool has_expr() const
        {
            for (auto &s : segs)
                if (s.kind == html_segment::expr) return true;
            return false;
        }
    };

    struct html_attr
    {
        html_value name;
        html_value value;
    };

    struct html_ir
    {
        acul::string_view tag;
        html_value id;
        acul::vector<html_value> classes;
        acul::vector<html_attr> attrs;
        html_value content;
        acul::unique_ptr<html_ir> next;
    };

    void parse_to_html_ir(struct html_node *node, html_ir &ir, const char *&pos);
    html_value parse_segments_full(acul::string_view val);
} // namespace ahtt