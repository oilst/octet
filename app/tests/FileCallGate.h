// Holds the calls that open a file, as macOS does while it asks the user for the access to a folder.
#pragma once

namespace octet::test {

/// Each call of fopen on a different thread waits from the constructor until open(). Only one object can
/// exist at a time.
class FileCallGate {
public:
    FileCallGate();
    ~FileCallGate() { open(); }
    FileCallGate(const FileCallGate&) = delete;
    FileCallGate& operator=(const FileCallGate&) = delete;

    /// The user answers the question.
    static void open();
    /// The number of calls that waited or wait.
    static int held();
    /// The number of these calls that are complete.
    static int completed();
};

} // namespace octet::test
