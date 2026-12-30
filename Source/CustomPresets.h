#pragma once
#include <JuceHeader.h>
#include <algorithm>
#include <limits>
#include <vector>

// User library stored as one XML file per preset inside genre sub-folders:
//
//   <UltimateReference>/Presets/<Genre>/<Preset>.scpreset
//
// The genre is the name of the folder that contains the file (preset files
// placed directly in Presets are treated as "Sin genero"). Moving a .scpreset
// file to another genre folder with Explorer is therefore enough to
// re-categorise it; the editor rescans the folder and refreshes the selectors
// and menus automatically. The favourite flag and metadata travel inside the
// preset file. Existing UserPresets.xml libraries are migrated once on first
// load (the legacy XML is kept untouched as a backup).
//
// Built-in song presets exported by the editor live in the same root genre
// folders and carry a "builtin" / "builtinIndex" mark, which the scanner
// skips (they are listed under their own section in the editor menu). The
// legacy reserved sub-folder "Canciones integradas" is still skipped.
class CustomPresets {
public:
    static constexpr const char* presetExtension = ".scpreset";
    static constexpr const char* builtinFolderName = "Canciones integradas";

    explicit CustomPresets (juce::File location)
        : folder (std::move (location)), root ("UserPresets") {}

    juce::File getFolder() const { return folder; }
    juce::File getBuiltinFolder() const { return folder.getChildFile (builtinFolderName); }

    static bool isReservedFolderName (const juce::String& name)
    {
        return name.trim().equalsIgnoreCase (builtinFolderName);
    }

    static juce::String sanitizeFileName (const juce::String& raw)
    {
        return sanitizePathComponent (raw);
    }

    juce::Result load()
    {
        WriteGuard guard;
        if (! guard.locked)
            return juce::Result::fail ("Biblioteca ocupada; intenta de nuevo.");
        return loadLocked();
    }

    // Rescans the folder only when something changed (file added, removed,
    // renamed, moved between genre folders or edited). Returns true when the
    // in-memory library was refreshed.
    bool refreshIfChanged()
    {
        if (computeSignature() == signature)
            return false;
        WriteGuard guard;
        if (! guard.locked)
            return false;
        return loadLocked().wasOk();
    }

    int size() const { return root.getNumChildren(); }
    juce::ValueTree get (int index) const { return root.getChild (index); }

    int indexOfName (const juce::String& name) const
    {
        const auto clean = name.trim();
        for (int i = 0; i < size(); ++i)
            if (get (i).getProperty ("name").toString().equalsIgnoreCase (clean))
                return i;
        return -1;
    }

    bool hasName (const juce::String& name, int except = -1) const
    {
        for (int i = 0; i < size(); ++i)
            if (i != except && get (i).getProperty ("name").toString().equalsIgnoreCase (name.trim()))
                return true;
        return false;
    }

    static juce::String normalizeGenre (const juce::String& g)
    {
        auto t = g.trim();
        if (t.isEmpty())
            return juce::String ("Sin genero");
        t = sanitizePathComponent (t);
        return t.isEmpty() ? juce::String ("Sin genero") : t;
    }

    static juce::String normalizeArtist (const juce::String& a)
    {
        auto t = a.trim();
        return t.isEmpty() ? juce::String ("Sin artista") : t;
    }

    juce::String genreAt (int index) const
    {
        return juce::isPositiveAndBelow (index, size())
                   ? normalizeGenre (get (index).getProperty ("genre").toString())
                   : juce::String ("Sin genero");
    }

    juce::String artistAt (int index) const
    {
        return juce::isPositiveAndBelow (index, size())
                   ? normalizeArtist (get (index).getProperty ("artist").toString())
                   : juce::String ("Sin artista");
    }

    bool isFavoriteAt (int index) const
    {
        return juce::isPositiveAndBelow (index, size())
               && bool (get (index).getProperty ("favorite", false));
    }

    juce::Result add (const juce::String& name, juce::ValueTree content)
    {
        return add (name, std::move (content), {}, {});
    }

    juce::Result add (const juce::String& name, juce::ValueTree content,
                      const juce::String& artist, const juce::String& genre)
    {
        WriteGuard guard;
        if (! guard.locked)
            return juce::Result::fail ("Biblioteca ocupada; intenta de nuevo.");
        if (! ensureFreshLocked())
            return juce::Result::fail ("No se pudo recargar la biblioteca de presets.");

        auto clean = name.trim();
        if (clean.isEmpty())
            return juce::Result::fail ("El nombre no puede estar vacio.");
        if (hasName (clean))
            return juce::Result::fail ("Ya existe un preset con ese nombre.");

        const auto folderGenre = normalizeGenre (genre);
        const auto genreDir = folder.getChildFile (folderGenre);
        auto dirResult = genreDir.createDirectory();
        if (dirResult.failed())
            return dirResult;

        juce::ValueTree v ("UserPreset");
        v.setProperty ("name", clean, nullptr);
        v.setProperty ("artist", normalizeArtist (artist), nullptr);
        v.setProperty ("genre", folderGenre, nullptr);
        v.setProperty ("favorite", false, nullptr);
        v.setProperty ("order", nextOrder(), nullptr);
        v.addChild (content.createCopy(), -1, nullptr);

        const auto target = uniqueFileIn (genreDir, sanitizePathComponent (clean));
        if (! writePresetFile (target, v))
            return juce::Result::fail ("No se pudo guardar el preset en su carpeta.");

        // The new entry carries the highest order value, so appending keeps
        // the same order a full rescan would produce.
        root.addChild (v, -1, nullptr);
        files.push_back (target);
        refreshSignature();
        return juce::Result::ok();
    }

    juce::Result overwrite (int index, juce::ValueTree content)
    {
        const auto expectedName = nameAt (index);
        WriteGuard guard;
        if (! guard.locked)
            return juce::Result::fail ("Biblioteca ocupada; intenta de nuevo.");
        if (! ensureFreshLocked())
            return juce::Result::fail ("No se pudo recargar la biblioteca de presets.");
        index = resolveIndex (index, expectedName);
        if (! juce::isPositiveAndBelow (index, size()))
            return juce::Result::fail ("Selecciona un preset personal.");

        auto v = get (index);
        v.removeAllChildren (nullptr);
        v.addChild (content.createCopy(), -1, nullptr);
        if (! writePresetFile (files[(size_t) index], v))
            return juce::Result::fail ("No se pudo guardar la biblioteca de presets.");
        refreshSignature();
        return juce::Result::ok();
    }

    juce::Result rename (int index, const juce::String& name)
    {
        const auto expectedName = nameAt (index);
        WriteGuard guard;
        if (! guard.locked)
            return juce::Result::fail ("Biblioteca ocupada; intenta de nuevo.");
        if (! ensureFreshLocked())
            return juce::Result::fail ("No se pudo recargar la biblioteca de presets.");
        index = resolveIndex (index, expectedName);
        if (! juce::isPositiveAndBelow (index, size()))
            return juce::Result::fail ("Selecciona un preset personal.");

        auto clean = name.trim();
        if (clean.isEmpty() || hasName (clean, index))
            return juce::Result::fail ("El nombre esta vacio o ya existe.");

        auto v = get (index);
        const auto oldName = v.getProperty ("name").toString();
        const auto oldFile = files[(size_t) index];
        const auto target = uniqueFileIn (oldFile.getParentDirectory(),
                                          sanitizePathComponent (clean), oldFile);
        v.setProperty ("name", clean, nullptr);
        if (! writePresetFile (target, v))
            return juce::Result::fail ("No se pudo guardar la biblioteca de presets.");

        if (target != oldFile)
        {
            if (! oldFile.deleteFile())
            {
                target.deleteFile();
                v.setProperty ("name", oldName, nullptr);
                return juce::Result::fail ("No se pudo renombrar el archivo del preset.");
            }
            files[(size_t) index] = target;
        }
        refreshSignature();
        return juce::Result::ok();
    }

    juce::Result setMetadata (int index, const juce::String& song,
                              const juce::String& artist, const juce::String& genre)
    {
        const auto expectedName = nameAt (index);
        WriteGuard guard;
        if (! guard.locked)
            return juce::Result::fail ("Biblioteca ocupada; intenta de nuevo.");
        if (! ensureFreshLocked())
            return juce::Result::fail ("No se pudo recargar la biblioteca de presets.");
        index = resolveIndex (index, expectedName);
        if (! juce::isPositiveAndBelow (index, size()))
            return juce::Result::fail ("Selecciona un preset personal.");

        auto clean = song.trim();
        if (clean.isEmpty() || hasName (clean, index))
            return juce::Result::fail ("El nombre esta vacio o ya existe.");

        const auto folderGenre = normalizeGenre (genre);
        const auto genreDir = folder.getChildFile (folderGenre);
        auto dirResult = genreDir.createDirectory();
        if (dirResult.failed())
            return dirResult;

        const auto oldFile = files[(size_t) index];
        const auto target = uniqueFileIn (genreDir, sanitizePathComponent (clean), oldFile);
        auto v = get (index);
        const auto oldName = v.getProperty ("name").toString();
        const auto oldArtist = v.getProperty ("artist").toString();
        const auto oldGenre = v.getProperty ("genre").toString();
        v.setProperty ("name", clean, nullptr);
        v.setProperty ("artist", normalizeArtist (artist), nullptr);
        v.setProperty ("genre", folderGenre, nullptr);
        if (! writePresetFile (target, v))
            return juce::Result::fail ("No se pudo guardar la biblioteca de presets.");

        if (target != oldFile)
        {
            if (! oldFile.deleteFile())
            {
                target.deleteFile();
                v.setProperty ("name", oldName, nullptr);
                v.setProperty ("artist", oldArtist, nullptr);
                v.setProperty ("genre", oldGenre, nullptr);
                return juce::Result::fail ("No se pudo mover el preset a su nueva carpeta de genero.");
            }
            files[(size_t) index] = target;
        }
        refreshSignature();
        return juce::Result::ok();
    }

    juce::Result setFavorite (int index, bool favorite)
    {
        const auto expectedName = nameAt (index);
        WriteGuard guard;
        if (! guard.locked)
            return juce::Result::fail ("Biblioteca ocupada; intenta de nuevo.");
        if (! ensureFreshLocked())
            return juce::Result::fail ("No se pudo recargar la biblioteca de presets.");
        index = resolveIndex (index, expectedName);
        if (! juce::isPositiveAndBelow (index, size()))
            return juce::Result::fail ("Selecciona un preset personal.");

        auto v = get (index);
        v.setProperty ("favorite", favorite, nullptr);
        if (! writePresetFile (files[(size_t) index], v))
            return juce::Result::fail ("No se pudo guardar la biblioteca de presets.");
        refreshSignature();
        return juce::Result::ok();
    }

private:
    struct WriteGuard
    {
        static juce::CriticalSection& inProcess()
        {
            static juce::CriticalSection c;
            return c;
        }
        juce::ScopedLock local { inProcess() };
        juce::InterProcessLock inter { "UltimateReferenceUserPresetLibrary" };
        bool locked = inter.enter (1500);
        ~WriteGuard() { if (locked) inter.exit(); }
    };

    struct ScanEntry
    {
        juce::ValueTree tree;
        juce::File file;
        juce::String genre;
        int order = std::numeric_limits<int>::max();
        juce::String sortName;
    };

    static juce::String sanitizePathComponent (const juce::String& raw)
    {
        auto s = raw.trim();
        if (s.isEmpty())
            return {};

        juce::String out;
        const juce::String illegal ("<>:\"/\\|?*");
        for (int i = 0; i < s.length(); ++i)
        {
            const auto ch = s[i];
            if (ch < 32 || illegal.containsChar (ch))
                out << '_';
            else
                out << ch;
        }

        while (out.endsWith (".") || out.endsWith (" "))
            out = out.dropLastCharacters (1);
        if (out.length() > 110)
            out = out.substring (0, 110).trimEnd();
        if (out.isEmpty())
            out = "_";

        const auto stem = out.upToFirstOccurrenceOf (".", false, false).toUpperCase();
        static const char* const reserved[] = {
            "CON", "PRN", "AUX", "NUL",
            "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
            "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"
        };
        for (const auto* r : reserved)
            if (stem == r)
            {
                out = "_" + out;
                break;
            }
        return out;
    }

    juce::String nameAt (int index) const
    {
        return juce::isPositiveAndBelow (index, size())
                   ? get (index).getProperty ("name").toString()
                   : juce::String();
    }

    int resolveIndex (int fallbackIndex, const juce::String& expectedName) const
    {
        if (expectedName.isNotEmpty())
        {
            const int found = indexOfName (expectedName);
            if (found >= 0)
                return found;
        }
        return fallbackIndex;
    }

    int nextOrder() const
    {
        int maxOrder = -1;
        bool any = false;
        for (int i = 0; i < size(); ++i)
            if (get (i).hasProperty ("order"))
            {
                maxOrder = juce::jmax (maxOrder, int (get (i).getProperty ("order")));
                any = true;
            }
        return any ? maxOrder + 1 : size();
    }

    juce::Result loadLocked()
    {
        auto dirResult = folder.createDirectory();
        if (dirResult.failed())
            return dirResult;
        if (! folder.isDirectory())
            return juce::Result::fail ("No se puede abrir la carpeta de presets.");

        migrateLegacyLibrary();

        std::vector<ScanEntry> entries;
        addFilesFromDirectory (folder, {}, entries);
        const auto subDirs = folder.findChildFiles (juce::File::findDirectories, false);
        for (const auto& sub : subDirs)
        {
            if (sub.isHidden() || sub.getFileName().startsWith (".")
                || isReservedFolderName (sub.getFileName()))
                continue;
            addFilesFromDirectory (sub, normalizeGenre (sub.getFileName()), entries);
        }

        std::sort (entries.begin(), entries.end(), [] (const ScanEntry& a, const ScanEntry& b)
        {
            if (a.order != b.order)
                return a.order < b.order;
            const int cmp = a.sortName.compareIgnoreCase (b.sortName);
            if (cmp != 0)
                return cmp < 0;
            return a.file.getFullPathName().compareIgnoreCase (b.file.getFullPathName()) < 0;
        });

        juce::ValueTree fresh ("UserPresets");
        std::vector<juce::File> freshFiles;
        for (auto& e : entries)
        {
            e.tree.setProperty ("genre", e.genre, nullptr);
            fresh.addChild (e.tree, -1, nullptr);
            freshFiles.push_back (e.file);
        }
        root = std::move (fresh);
        files = std::move (freshFiles);
        refreshSignature();
        return juce::Result::ok();
    }

    void addFilesFromDirectory (const juce::File& dir, const juce::String& genre,
                                std::vector<ScanEntry>& entries) const
    {
        const auto found = dir.findChildFiles (juce::File::findFiles, false,
                                               juce::String ("*") + presetExtension);
        for (const auto& f : found)
        {
            if (f.isHidden() || f.getFileName().startsWith ("."))
                continue;
            auto xml = juce::XmlDocument::parse (f);
            if (xml == nullptr || ! xml->hasTagName ("UserPreset"))
                continue;
            auto v = juce::ValueTree::fromXml (*xml);
            if (! v.isValid() || ! v.hasType ("UserPreset"))
                continue;
            if (bool (v.getProperty ("builtin", false)) || v.hasProperty ("builtinIndex"))
                continue;   // built-in song: listed in its own menu section

            auto name = v.getProperty ("name").toString().trim();
            if (name.isEmpty())
            {
                name = f.getFileNameWithoutExtension();
                v.setProperty ("name", name, nullptr);
            }
            v.setProperty ("genre", genre, nullptr);
            if (! v.hasProperty ("favorite"))
                v.setProperty ("favorite", false, nullptr);
            const int order = v.hasProperty ("order")
                                  ? int (v.getProperty ("order"))
                                  : std::numeric_limits<int>::max();
            entries.push_back ({ std::move (v), f, genre, order, name });
        }
    }

    void migrateLegacyLibrary() const
    {
        const auto legacy = folder.getSiblingFile ("UserPresets.xml");
        const auto marker = folder.getChildFile (".migrated_from_xml");
        if (marker.existsAsFile() || ! legacy.existsAsFile())
            return;

        bool hasPresets = ! folder.findChildFiles (juce::File::findFiles, false,
                                                   juce::String ("*") + presetExtension).isEmpty();
        if (! hasPresets)
            for (const auto& d : folder.findChildFiles (juce::File::findDirectories, false))
            {
                if (d.isHidden() || d.getFileName().startsWith (".")
                    || isReservedFolderName (d.getFileName()))
                    continue;
                if (! d.findChildFiles (juce::File::findFiles, false,
                                        juce::String ("*") + presetExtension).isEmpty())
                {
                    hasPresets = true;
                    break;
                }
            }
        if (hasPresets)
            return;

        auto xml = juce::XmlDocument::parse (legacy);
        if (xml == nullptr || ! xml->hasTagName ("UserPresets"))
            return;
        auto v = juce::ValueTree::fromXml (*xml);
        if (! v.isValid() || ! v.hasType ("UserPresets"))
            return;

        bool allOk = true;
        for (int i = 0; i < v.getNumChildren(); ++i)
        {
            auto child = v.getChild (i);
            if (! child.hasType ("UserPreset"))
                continue;

            auto preset = child.createCopy();
            auto name = preset.getProperty ("name").toString().trim();
            if (name.isEmpty())
                continue;
            preset.setProperty ("name", name, nullptr);
            if (! preset.hasProperty ("artist"))
                preset.setProperty ("artist", "Sin artista", nullptr);
            if (! preset.hasProperty ("favorite"))
                preset.setProperty ("favorite", false, nullptr);
            preset.setProperty ("order", i, nullptr);

            const auto genre = normalizeGenre (preset.getProperty ("genre").toString());
            preset.setProperty ("genre", genre, nullptr);

            const auto genreDir = folder.getChildFile (genre);
            if (genreDir.createDirectory().failed())
            {
                allOk = false;
                break;
            }
            const auto target = uniqueFileIn (genreDir, sanitizePathComponent (name));
            if (! writePresetFile (target, preset))
            {
                allOk = false;
                break;
            }
        }

        if (! allOk)
            return;

        marker.replaceWithText ("Migrated from UserPresets.xml; the legacy XML is kept as a backup.\n");
    }

    juce::File uniqueFileIn (const juce::File& dir, const juce::String& baseName,
                             const juce::File& except = {}) const
    {
        const auto cleanBase = baseName.isEmpty() ? juce::String ("Preset") : baseName;
        for (int n = 1; n < 100000; ++n)
        {
            const auto suffix = n == 1 ? juce::String() : " (" + juce::String (n) + ")";
            const auto candidate = dir.getChildFile (cleanBase + suffix + presetExtension);
            if (candidate == except || ! candidate.exists())
                return candidate;
        }
        return dir.getChildFile (cleanBase + " (" + juce::String (juce::Time::currentTimeMillis())
                                 + ")" + presetExtension);
    }

    bool writePresetFile (const juce::File& target, const juce::ValueTree& preset) const
    {
        if (target.getParentDirectory().createDirectory().failed())
            return false;
        auto xml = preset.createXml();
        if (xml == nullptr)
            return false;
        return target.replaceWithText (xml->toString());
    }

    // FNV-1a 64-bit over (path, genre, size, mtime) sorted by path: replaces
    // building one giant String with incremental concatenations.
    juce::uint64 computeSignature() const
    {
        struct Item
        {
            juce::String path;
            juce::String genre;
            juce::int64 size = 0;
            juce::int64 mtime = 0;
        };
        std::vector<Item> items;

        auto collect = [&items] (const juce::File& dir, const juce::String& genre)
        {
            const auto found = dir.findChildFiles (juce::File::findFiles, false,
                                                   juce::String ("*") + presetExtension);
            for (const auto& f : found)
            {
                if (f.isHidden() || f.getFileName().startsWith ("."))
                    continue;
                items.push_back ({ f.getFullPathName(), genre, (juce::int64) f.getSize(),
                                   (juce::int64) f.getLastModificationTime().toMilliseconds() });
            }
        };

        if (folder.isDirectory())
        {
            collect (folder, {});
            for (const auto& d : folder.findChildFiles (juce::File::findDirectories, false))
                if (! d.isHidden() && ! d.getFileName().startsWith (".")
                    && ! isReservedFolderName (d.getFileName()))
                    collect (d, d.getFileName());
        }

        std::sort (items.begin(), items.end(), [] (const Item& a, const Item& b)
        {
            return a.path < b.path;
        });

        juce::uint64 hash = 1469598103934665603ULL;
        auto mixU = [&hash] (juce::uint64 v) { hash ^= v; hash *= 1099511628211ULL; };
        auto mixS = [&mixU] (const juce::String& s)
        {
            for (int i = 0; i < s.length(); ++i)
                mixU (static_cast<juce::uint64> (s[i]) + 0x100u);
            mixU (0xffu);
        };

        for (const auto& i : items)
        {
            mixS (i.path);
            mixS (i.genre);
            mixU (static_cast<juce::uint64> (i.size));
            mixU (static_cast<juce::uint64> (i.mtime));
        }
        return hash;
    }

    // Caller must hold WriteGuard. Re-parses the library only when the folder
    // drifted on disk since the last load; stat-only walk otherwise.
    bool ensureFreshLocked()
    {
        if (computeSignature() == signature)
            return true;
        return loadLocked().wasOk();
    }

    void refreshSignature() { signature = computeSignature(); }

    juce::File folder;
    juce::ValueTree root;
    std::vector<juce::File> files;
    juce::uint64 signature = 0;
};
