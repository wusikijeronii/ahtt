#pragma once

#include <acul/hash/hashset.hpp>
#include <acul/string/sstream.hpp>
#include "parser.hpp"

#define AHTT_PARSE_DEFAULT     0x0
#define AHTT_PARSE_BLOCK_ADDED 0x1

namespace ahtt
{
    class translator
    {
    public:
        translator(ahtt::parser &parser) : _p(parser) {}

        void parse_tokens()
        {
            node_list ast;
            parse_tokens(_p.ast, ast);
            _ast = acul::move(ast);
        }

        void write_to_stream(acul::stringstream &ss, const acul::string &template_name);

    private:
        parser &_p;
        acul::hashset<acul::string> _includes_map;
        acul::hashmap<acul::string, acul::unique_ptr<mixin_decl_node>> _mixins_map;
        acul::unique_ptr<external_node> _external;
        html_node *_doctype = nullptr;
        node_list _ast;

        int build_html(node_list &ast, html_node *node);
        void build_external_node(external_node *current);
        int parse_node(ahtt::node *node, node_list &ast);

        inline int parse_tokens(node_list &elements, node_list &ast)
        {
            int flags = AHTT_PARSE_DEFAULT;
            for (auto &node : elements) flags |= parse_node(node.get(), ast);
            return flags;
        }

        inline void parse_mixin(mixin_decl_node *origin, mixin_decl_node *m)
        {
            m->name = origin->name;
            m->args = acul::move(origin->args);
            m->pos = origin->pos;
            int flags = parse_tokens(origin->children, m->children);
            m->has_block = flags & AHTT_PARSE_BLOCK_ADDED;
        }

        acul::stringstream &write_node_list(acul::stringstream &ss, const node_list &nodes, const char *ss_out,
                                            const char *indent);
    };
} // namespace ahtt