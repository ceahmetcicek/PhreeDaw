#include "ProjectMedia.h"

#include <array>
#include <cstring>
#include <map>

namespace phree::m3
{

namespace
{
    /// Byte-for-byte comparison without loading either file whole: audio can
    /// be hundreds of megabytes and this runs on the message thread.
    bool sameFileContents (const juce::File& first, const juce::File& second)
    {
        if (first.getSize() != second.getSize())
            return false;

        juce::FileInputStream firstStream (first), secondStream (second);

        if (! firstStream.openedOk() || ! secondStream.openedOk())
            return false;

        std::array<char, 64 * 1024> firstBlock {}, secondBlock {};

        for (;;)
        {
            const auto firstRead = firstStream.read (firstBlock.data(),
                                                     (int) firstBlock.size());
            const auto secondRead = secondStream.read (secondBlock.data(),
                                                       (int) secondBlock.size());

            if (firstRead != secondRead)
                return false;

            if (firstRead <= 0)
                return firstRead == 0;   // both at EOF, or both failed

            if (std::memcmp (firstBlock.data(), secondBlock.data(),
                             (std::size_t) firstRead) != 0)
                return false;
        }
    }

    juce::String portable (const juce::String& path)
    {
        // Windows returns backslashes; the model stores '/', which stays
        // readable and which juce::File accepts on the next load (ADR 0103).
        return path.replaceCharacter ('\\', '/');
    }
} // namespace

juce::File projectMediaDirectory (const juce::File& projectFile)
{
    return projectFile.getParentDirectory()
                      .getChildFile (projectFile.getFileNameWithoutExtension() + " Media");
}

juce::File projectFileForSave (const juce::File& chosen)
{
    if (chosen == juce::File())
        return {};

    if (chosen.isDirectory())
        return chosen.getChildFile (chosen.getFileName() + ".phd");

    const auto parent = chosen.getParentDirectory();
    const auto stem = chosen.getFileNameWithoutExtension();

    if (stem.isEmpty())
        return {};

    // Already a bundle (`Song/Song.phd`): keep it where it is. Otherwise the
    // chosen name becomes the folder and the project file inside it.
    if (parent.getFileName().equalsIgnoreCase (stem))
        return chosen;

    return parent.getChildFile (stem).getChildFile (stem + ".phd");
}

juce::File projectFileInFolder (const juce::File& folder)
{
    if (! folder.isDirectory())
        return {};

    const auto named = folder.getChildFile (folder.getFileName() + ".phd");

    if (named.existsAsFile())
        return named;

    const auto files = folder.findChildFiles (juce::File::findFiles, false, "*.phd");
    return files.size() == 1 ? files.getFirst() : juce::File();
}

juce::File resolveProjectPath (const juce::File& projectFile, const juce::String& storedPath)
{
    if (storedPath.isEmpty())
        return {};

    if (juce::File::isAbsolutePath (storedPath))
        return juce::File (storedPath);

    return projectFile.getParentDirectory().getChildFile (storedPath);
}

bool isDefaultProjectLocation (const juce::File& projectFile, const juce::File& projectFolder)
{
    return projectFile != juce::File()
        && projectFolder != juce::File()
        && projectFile.isAChildOf (projectFolder);
}

juce::String collectProjectMedia (const juce::File& projectFile, const juce::File& source,
                                  const juce::String& subfolder, juce::String& error)
{
    error.clear();

    if (! source.existsAsFile())
    {
        error = "file not found";
        return {};
    }

    const auto projectFolder = projectFile.getParentDirectory();
    const auto media = projectMediaDirectory (projectFile);

    if (source.isAChildOf (media))
        return portable (source.getRelativePathFrom (projectFolder));

    const auto folder = subfolder.isEmpty() ? media : media.getChildFile (subfolder);

    if (! folder.createDirectory())
    {
        error = "cannot create " + folder.getFullPathName();
        return {};
    }

    auto target = folder.getChildFile (source.getFileName());

    // Two clips may load files with the same name. Never overwrite the copy
    // another clip points at: reuse it when the bytes are identical, and
    // otherwise pick a free name.
    for (int number = 2; target.existsAsFile(); ++number)
    {
        if (sameFileContents (target, source))
            return portable (target.getRelativePathFrom (projectFolder));

        target = folder.getChildFile (source.getFileNameWithoutExtension()
                                      + " (" + juce::String (number) + ")"
                                      + source.getFileExtension());
    }

    if (! source.copyFileTo (target))
    {
        error = "cannot copy to " + target.getFullPathName();
        return {};
    }

    return portable (target.getRelativePathFrom (projectFolder));
}

CollectedProject collectAllProjectMedia (const model::Project& project,
                                         const juce::File& sourceFile,
                                         const juce::File& targetFile,
                                         const juce::File& keepAbsolute)
{
    CollectedProject result;

    const auto sourceFolder = sourceFile.getParentDirectory();
    std::map<juce::String, juce::String> collected;

    const auto collect = [&] (const juce::String& storedPath,
                              const juce::String& subfolder) -> juce::String
    {
        if (storedPath.isEmpty())
            return storedPath;

        const auto source = juce::File::isAbsolutePath (storedPath)
                                ? juce::File (storedPath)
                                : sourceFolder.getChildFile (storedPath);

        // Factory samples stay with the installation (ADR 0104): copying the
        // installed pack into every project would only duplicate it.
        if (keepAbsolute != juce::File() && source.isAChildOf (keepAbsolute))
            return storedPath;

        const auto key = source.getFullPathName();
        const auto absoluteInput = juce::File::isAbsolutePath (storedPath);

        if (const auto it = collected.find (key); it != collected.end())
            return it->second;

        if (! source.existsAsFile())
        {
            // Keep an absolute path, not a relative one that would resolve in
            // the wrong folder after the save. The report names the file.
            result.report.missing.addIfNotAlreadyThere (key);
            const auto absolute = absoluteInput ? storedPath : portable (key);
            collected[key] = absolute;
            return absolute;
        }

        juce::String error;
        const auto relative = collectProjectMedia (targetFile, source, subfolder, error);

        if (relative.isEmpty())
        {
            result.report.failed.addIfNotAlreadyThere (key + ": " + error);
            const auto absolute = absoluteInput ? storedPath : portable (key);
            collected[key] = absolute;
            return absolute;
        }

        ++result.report.files;
        collected[key] = relative;
        return relative;
    };

    const auto audioPath = [&collect] (const std::string& path) -> std::string
    {
        return collect (juce::String::fromUTF8 (path.c_str()), "Audio").toStdString();
    };

    const auto instrument = [&collect] (const std::string& key) -> std::string
    {
        const std::string prefix = "sample:";

        if (key.rfind (prefix, 0) == 0 && key.size() > prefix.size())
            return prefix
                 + collect (juce::String::fromUTF8 (key.c_str() + prefix.size()),
                            "Audio").toStdString();

        return key;
    };

    const auto insertState = [&collect] (const model::Insert& insert) -> std::string
    {
        if (insert.key != "phly:convolve")
            return insert.state;

        juce::StringArray lines;

        for (const auto& line : juce::StringArray::fromLines (juce::String (insert.state)))
            lines.add (line.startsWith ("ir=")
                           ? "ir=" + collect (line.substring (3).trim(), "Impulse Responses")
                           : line);

        return lines.joinIntoString ("\n").toStdString();
    };

    const auto pluginState = [&collect] (const model::Track& track) -> std::string
    {
        if (track.instrument != "drumrack" && track.instrument != "multisample")
            return track.pluginState;

        // Pads and zones keep their files as "pad3.path=..." lines (ADR 0105, 0107).
        juce::StringArray lines;

        for (const auto& line : juce::StringArray::fromLines (juce::String (track.pluginState)))
        {
            const auto name = line.upToFirstOccurrenceOf ("=", false, false);

            lines.add (name.endsWith (".path")
                           ? name + "=" + collect (line.fromFirstOccurrenceOf ("=", false, false),
                                                   "Audio")
                           : line);
        }

        return lines.joinIntoString ("\n").toStdString();
    };

    result.project = model::withRewrittenMedia (project, audioPath, instrument,
                                                insertState, pluginState);
    return result;
}

model::Project projectWithAbsoluteMedia (const model::Project& project,
                                         const juce::File& projectFile)
{
    const auto absolute = [&projectFile] (const std::string& path) -> std::string
    {
        return resolveProjectPath (projectFile, juce::String::fromUTF8 (path.c_str()))
            .getFullPathName().toStdString();
    };

    const auto instrument = [&absolute] (const std::string& key) -> std::string
    {
        const std::string prefix = "sample:";

        if (key.rfind (prefix, 0) == 0 && key.size() > prefix.size())
            return prefix + absolute (key.substr (prefix.size()));

        return key;
    };

    const auto insertState = [&absolute] (const model::Insert& insert) -> std::string
    {
        if (insert.key != "phly:convolve")
            return insert.state;

        juce::StringArray lines;

        for (const auto& line : juce::StringArray::fromLines (juce::String (insert.state)))
            lines.add (line.startsWith ("ir=")
                           ? "ir=" + juce::String (absolute (line.substring (3).trim().toStdString()))
                           : line);

        return lines.joinIntoString ("\n").toStdString();
    };

    const auto pluginState = [&absolute] (const model::Track& track) -> std::string
    {
        if (track.instrument != "drumrack" && track.instrument != "multisample")
            return track.pluginState;

        // Pads and zones keep their files as "pad3.path=..." lines (ADR 0105, 0107).
        juce::StringArray lines;

        for (const auto& line : juce::StringArray::fromLines (juce::String (track.pluginState)))
            lines.add (line.upToFirstOccurrenceOf ("=", false, false).endsWith (".path")
                           ? line.upToFirstOccurrenceOf ("=", true, false)
                                 + juce::String (absolute (line.fromFirstOccurrenceOf ("=", false, false).toStdString()))
                           : line);

        return lines.joinIntoString ("\n").toStdString();
    };

    return model::withRewrittenMedia (project, absolute, instrument, insertState, pluginState);
}

} // namespace phree::m3
