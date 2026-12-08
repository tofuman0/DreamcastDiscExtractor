#include "image.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace
{
constexpr size_t SectorSize = 2048;
constexpr uint32_t RootSector = 20;
constexpr uint32_t FileSector = 21;
constexpr std::string_view Payload = "test payload";

void WriteFile(const std::filesystem::path& path, std::string_view data)
{
    std::ofstream output(path, std::ios::binary);
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!output)
    {
        throw std::runtime_error("Failed to write test fixture");
    }
}

void WriteBothEndian(char* field, uint32_t value)
{
    for (size_t index = 0; index < 4; index++)
    {
        const auto byte = static_cast<char>((value >> (index * 8)) & 0xFF);
        field[index] = byte;
        field[7 - index] = byte;
    }
}

size_t WriteDirectoryRecord(char* record, uint32_t sector, uint32_t size,
                            bool directory, std::string_view name)
{
    const size_t length = 33 + name.size() + (name.size() % 2 == 0 ? 1 : 0);
    record[0] = static_cast<char>(length);
    WriteBothEndian(record + 2, sector);
    WriteBothEndian(record + 10, size);
    record[25] = directory ? 2 : 0;
    record[28] = 1;
    record[31] = 1;
    record[32] = static_cast<char>(name.size());
    name.copy(record + 33, name.size());
    return length;
}

void WriteTrack(const std::filesystem::path& path, uint32_t base, size_t pregap,
                std::string_view filename = "TEST.BIN;1")
{
    std::string data((pregap + FileSector + 1) * SectorSize, '\0');
    char* const pvd = data.data() + (pregap + 16) * SectorSize;
    std::string_view("\1CD001\1").copy(pvd, 7);
    WriteDirectoryRecord(pvd + 156, base + RootSector, SectorSize, true, std::string_view("\0", 1));

    if (!filename.empty())
    {
        char* root = data.data() + (pregap + RootSector) * SectorSize;
        root += WriteDirectoryRecord(root, base + RootSector, SectorSize, true, std::string_view("\0", 1));
        root += WriteDirectoryRecord(root, base + RootSector, SectorSize, true, std::string_view("\1", 1));
        WriteDirectoryRecord(root, base + FileSector, Payload.size(), false, filename);
    }

    Payload.copy(data.data() + (pregap + FileSector) * SectorSize, Payload.size());
    WriteFile(path, data);
}

void RequireExtraction(const std::filesystem::path& cue, size_t tracks)
{
    const DiscExtractor::Image image(cue);
    if (image.GetTrackCount() != tracks || image.GetFiles().size() != 1 ||
        image.GetFiles().front().m_Path != "TEST.BIN")
    {
        throw std::runtime_error("Unexpected CUE file list");
    }

    const auto output = cue.parent_path() / "output";
    std::filesystem::create_directories(output);
    const auto extracted = output / "TEST.BIN";
    std::filesystem::remove(extracted);
    image.Extract(output, false, [](const DiscExtractor::Progress&) {});
    std::ifstream input(extracted, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (bytes != Payload)
    {
        throw std::runtime_error("CUE extraction read the wrong sector");
    }
}
}

int main()
{
    try
    {
        const auto directory = std::filesystem::current_path() / "cue-test-fixtures";
        std::filesystem::create_directories(directory);
        const auto cue = directory / "test.cue";
        const auto track = directory / "game track.bin";
        WriteTrack(directory / "low.bin", 0, 0, "WARNING.TXT;1");
        WriteFile(directory / "audio.bin", std::string(2352, '\0'));

        WriteFile(cue,
                  "REM SINGLE-DENSITY AREA\n"
                  "FILE low.bin BINARY\n"
                  "  TRACK 01 MODE1/2048\n"
                  "    INDEX 01 00:00:00\n"
                  "FILE audio.bin BINARY\n"
                  "  TRACK 02 AUDIO\n"
                  "    INDEX 01 00:00:00\n"
                  "REM HIGH-DENSITY AREA\n"
                  "FILE \"game track.bin\" BINARY\n"
                  "  TRACK 03 MODE1/2048\n"
                  "    INDEX 00 00:00:00\n"
                  "    INDEX 01 00:00:01\n");
        WriteTrack(track, 45001, 1);
        RequireExtraction(cue, 3);

        WriteFile(cue, "FILE \"game track.bin\" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n");
        WriteTrack(track, 0, 0);
        RequireExtraction(cue, 1);

        WriteTrack(track, 0, 0, "");
        try
        {
            const DiscExtractor::Image image(cue);
        }
        catch (const std::runtime_error&)
        {
            return 0;
        }
        throw std::runtime_error("Blank ISO root directory was accepted");
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
