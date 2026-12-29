#pragma once
#include "platform/vita_import.hpp"
#include "platform/vita_import_archive.hpp"
#include "platform/dialogs.hpp"
#include "platform/ui_text.hpp"
#include <SDL3/SDL.h>
#include <memory>
#include <mutex>

namespace vitaimport {
// Only the picker callback runs on another thread. Conversion and installation
// run on the game's main thread; callbacks retain no pointers to an App or
// Viewer.
struct Session {
    enum State { Idle, Picking, Confirm, Result } state = Idle;
    struct Choice {
        std::mutex mutex;
        bool ready = false;
        std::string path, error;
    };
    std::shared_ptr<Choice> choice;
    Plan plan;
    std::string game, message;
    std::string scratch; // (the profile's folder: an archive picked is unpacked under it)
    bool succeeded = false;
    int focus = 1;
    // (the game's step once the files are in place - CR1: data.dat made from them -, and the files it looks at: install's)
    Commit commit;
    std::vector<std::string> watch;
    bool active() const { return state != Idle; }
    void cancel() {
        choice.reset();
        state = Idle;
    }
    template <class Make> void prepareFrom(Make make) {
        succeeded = false;
        focus = 1;
        try {
            plan = make();
            message = uitext::trf("Found {0} save slot(s).", {std::to_string(plan.slots)}) + "\n" + uitext::tr("Existing saves will be backed up.") + "\n";
            if (!plan.warnings.empty())
                message += uitext::tr("Invalid suspend skipped.") + std::string(" ");
            message += uitext::tr("Import now?");
            state = Confirm;
        } catch (const std::exception &e) {
            message = uitext::trf("Import failed: {0}", {e.what()});
            state = Result;
            focus = 0;
        }
    }
    void prepareFolder(const std::string &path) {
        prepareFrom([&] { return prepare(path, game); });
    }
    // (an archive of the export - Android's pick: a file, or a content:// URI -, unpacked in a folder of
    // its own under `scratch`, gone after)
    void prepareArchivePick(const std::string &path) {
        prepareFrom([&] { return prepareArchive(path, scratch, game); });
    }
    // `profile`: the profile's folder (an archive's saves unpacked under it). Android's SDL has no folder
    // picker: there the export's folder is picked packed as a .zip, .7z or .rar
    void begin(const std::string &which, SDL_Window *window, const std::string &profile = std::string()) {
        if (active())
            return;
        game = which;
        scratch = profile;
        plan = Plan();
        message.clear();
        succeeded = false;
        focus = 1;
        if (const char *test = SDL_getenv("CR_TEST_VITA_IMPORT")) {
            std::error_code ec;
            if (fs::is_regular_file(fs::u8path(test), ec))
                prepareArchivePick(test);
            else
                prepareFolder(test);
            return;
        }
        choice = std::make_shared<Choice>();
        state = Picking;
        auto *holder = new std::shared_ptr<Choice>(choice);
        const SDL_DialogFileCallback picked = [](void *data, const char *const *list, int) {
            std::unique_ptr<std::shared_ptr<Choice>> keep(static_cast<std::shared_ptr<Choice> *>(data));
            std::lock_guard<std::mutex> lock((*keep)->mutex);
            if (!list)
                (*keep)->error = SDL_GetError();
            else if (list[0])
                (*keep)->path = list[0];
            (*keep)->ready = true;
        };
#ifdef SDL_PLATFORM_ANDROID
        // (SDL keeps the filters until it answers: static)
        static const SDL_DialogFileFilter kArchives[] = {{".zip, .7z, .rar", "zip;7z;rar"}, {"*", "*"}};
        crShowOpenFileDialog(picked, holder, window, kArchives, 2, nullptr, false);
#else
        crShowOpenFolderDialog(picked, holder, window, nullptr, false);
#endif
    }
    void poll() {
        if (state != Picking || !choice)
            return;
        std::string path, error;
        {
            std::lock_guard<std::mutex> lock(choice->mutex);
            if (!choice->ready)
                return;
            path = choice->path;
            error = choice->error;
        }
        choice.reset();
        if (!error.empty()) {
            state = Result;
#ifdef SDL_PLATFORM_ANDROID
            message = uitext::trf("Cannot open the file picker: {0}", {error});
#else
            message = uitext::trf("Cannot open the folder picker: {0}", {error});
#endif
            focus = 0;
        } else if (path.empty())
            state = Idle;
        else
#ifdef SDL_PLATFORM_ANDROID
            prepareArchivePick(path);
#else
            prepareFolder(path);
#endif
    }
    void answer(bool yes, const std::string &profile) {
        if (state == Confirm) {
            if (!yes) {
                cancel();
                return;
            }
            try {
                std::string leftover;
                const std::string backup = install(plan, profile, {}, &leftover, commit, watch);
                if (!leftover.empty()) // (imported: the next start removes the marker once it finds every file in place)
                    SDL_Log("vita import: %s", leftover.c_str());
                succeeded = true;
                message = uitext::trf("Imported {0} save slot(s).", {std::to_string(plan.slots)}) + "\n";
                if (!backup.empty())
                    message += uitext::tr("Previous saves backed up.") + std::string("\n");
                if (!plan.warnings.empty())
                    message += uitext::tr("Invalid suspend skipped.") + std::string(" ");
                message += uitext::tr("Load from the title.");
            } catch (const std::exception &e) {
                succeeded = false;
                message = uitext::trf("Import failed: {0}", {e.what()});
            }
            state = Result;
            focus = 0;
        } else if (state == Result)
            cancel();
    }
};
} // namespace vitaimport
