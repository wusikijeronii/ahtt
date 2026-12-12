#include <acul/log.hpp>
#include <ahtt/version.h>
#include <args.hxx>
#include "linker.hpp"
#include "translator.hpp"

#define AHTT_ARGS_ERR     -1
#define AHTT_ARGS_SUCCESS 0
#define AHTT_ARGS_HELP    1
#define AHTT_ARGS_VERSION 2

struct args_t
{
    acul::path input;
    acul::path base_dir;
    acul::string output;
    acul::string dep_file;
};

void print_version() { acul::cout << "ahtt version " << AHTT_VERSION_STRING << "\n"; }

struct argument_reader
{
    bool operator()(const auto &, const auto &value, acul::string &destination) const
    {
        destination.assign(value.data(), value.size());
        return true;
    }
};

int parse_args(int argc, char **argv, args_t &args)
{
    args::ArgumentParser parser("ahtt " AHTT_VERSION_STRING);
    args::HelpFlag help(parser, "help", "Show help", {'h', "help"});
    args::Flag version(parser, "version", "Show version", {'v', "version"}, args::Options::KickOut);

    args::ValueFlag<acul::string, argument_reader> input(parser, "file", "Input .at template", {'i', "input"}, args::Options::Required);
    args::ValueFlag<acul::string, argument_reader> output(parser, "dir", "Output .hpp file", {'o', "output"}, args::Options::Required);
    args::ValueFlag<acul::string, argument_reader> base_dir(parser, "dir", "Base directory", {"base-dir"});
    args::ValueFlag<acul::string, argument_reader> dep_file(parser, "file", "Dependency file", {"dep-file"});

    try
    {
        parser.ParseCLI(argc, argv);
    }
    catch (const args::Help &)
    {
        acul::cout << parser;
        return AHTT_ARGS_HELP;
    }
    catch (const args::ParseError &e)
    {
        acul::cerr << e.what() << "\n" << parser;
        return AHTT_ARGS_ERR;
    }
    catch (const args::ValidationError &e)
    {
        acul::cerr << e.what() << "\n" << parser;
        return AHTT_ARGS_ERR;
    }
    catch (const args::Completion &c)
    {
        acul::cout << c.what();
        return AHTT_ARGS_HELP;
    }
    catch (...)
    {
        acul::cerr << "Unknown argument error\n";
        return AHTT_ARGS_ERR;
    }

    if (version)
    {
        print_version();
        return AHTT_ARGS_VERSION;
    }

    args.input = acul::string(args::get(input).c_str());
    args.output = acul::string(args::get(output).c_str());
    if (base_dir) args.base_dir = acul::string(args::get(base_dir).c_str());
    if (dep_file) args.dep_file = acul::string(args::get(dep_file).c_str());
    return AHTT_ARGS_SUCCESS;
}

int main(int argc, char *argv[])
{
    args_t args;
    switch (parse_args(argc, argv, args))
    {
        case AHTT_ARGS_HELP:
        case AHTT_ARGS_VERSION:
            return 0;
        case AHTT_ARGS_ERR:
            return 1;
        default:
            break;
    }

    acul::task::service_dispatch sd;
    sd.run();
    auto *ls = acul::alloc<acul::log::log_service>();
    sd.register_service(ls);
    ls->level = acul::log::level::trace;
    auto *app_logger = ls->add_logger<acul::log::console_logger>("console");
    app_logger->set_pattern("[%(level_name)] %(message)\n");
    acul::log::set_default_logger(app_logger);

    LOG_INFO("Translating template: %s", args.input.str().c_str());
    int ret = EXIT_SUCCESS;
    try
    {
        ahtt::parser p;
        ahtt::io_info io;
        ahtt::load_template(args.input, p, io);
        ahtt::linker l(p);
        l.link(args.base_dir, io);
        ahtt::translator tr(p);
        tr.parse_tokens();
        acul::stringstream ss;
        tr.write_to_stream(ss, args.input.stem());
        LOG_INFO("Writing to %s", args.output.c_str());

        auto file_content = ss.str();
        if (!acul::fs::write_binary(args.output, file_content.data(), file_content.size()))
            throw acul::runtime_error(acul::format("Failed to write file: %s", args.output.c_str()));

        if (!args.dep_file.empty())
        {
            LOG_INFO("Writing dependency file: %s", args.dep_file.c_str());
            acul::stringstream ss_dep;
            ss_dep << args.output << ": \\\n";
            for (size_t i = 0; i < io.size(); ++i)
            {
                ss_dep << "    " << io[i].path.str();
                if (i != io.size() - 1) ss_dep << " \\\n";
            }
            auto dep_content = ss_dep.str();
            if (!acul::fs::write_binary(args.dep_file, dep_content.data(), dep_content.size()))
                throw acul::runtime_error(acul::format("Failed to write file: %s", args.dep_file.c_str()));
        }
    }
    catch (const acul::std_exception &e)
    {
        LOG_ERROR("%s", e.what());
        ret = EXIT_FAILURE;
    }
    ls->await();
    return ret;
}