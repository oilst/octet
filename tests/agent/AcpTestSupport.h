// A fake `agy` that speaks the Agent Client Protocol (F5). The messages have the forms of the documentation
// of the protocol and of the tool.
#pragma once
#include "AgentTestSupport.h"
#include <memory>
#include <string>
#include <vector>

namespace octet::test {

/// The program is in Perl, because a shell reads a line of 5 MB one byte at a time. It writes each message
/// that it gets as one line into $T/messages, but the audio goes into $T/data.
inline constexpr const char* kAcpProgram = R"perl(
use strict;
use warnings;
use JSON::PP;
use IO::Handle;
my $json = JSON::PP->new->utf8->canonical;
STDOUT->autoflush(1);
open(my $log, '>>', "$T/messages") or die;
$log->autoflush(1);

our @models = ('gemini-4-neon', 'gemini-4-pro-high', 'gemini-5', 'gemini-4-orchestrator', 'claude-5');
our @levels = ('low', 'medium', 'high');
our %value = (model => 'gemini-4-neon', thought_level => 'medium', mode => 'default');
our $session = 'session-1';
our $plans = 0; # GrooveLM sets the mode "plan" two times. The prompt follows

sub send_line { print STDOUT $json->encode($_[0]), "\n"; }
sub answer { my ($m, $result) = @_; send_line({jsonrpc => '2.0', id => $m->{id}, result => $result}); }
sub failure {
    my ($m, $code, $text, $data) = @_;
    my $error = {code => $code, message => $text};
    $error->{data} = $data if defined $data;
    send_line({jsonrpc => '2.0', id => $m->{id}, error => $error});
}
sub update { # the update, and the session if it is a different one
    my ($update, $id) = @_;
    send_line({jsonrpc => '2.0', method => 'session/update',
               params => {sessionId => $id // $session, update => $update}});
}
sub change { # the program changes an option by itself
    $value{$_[0]} = $_[1];
    update({sessionUpdate => 'config_option_update', configOptions => $main::options->()});
}
sub text { update({sessionUpdate => 'agent_message_chunk', content => {type => 'text', text => $_[0]}}); }
sub request {
    send_line({jsonrpc => '2.0', id => $_[0], method => $_[1], params => {sessionId => $session}});
}
sub option {
    my ($id, @values) = @_;
    return {id => $id, name => $id, category => $id, type => 'select', currentValue => $value{$id},
            options => [map { {value => $_, name => ucfirst($_)} } @values]};
}
our $options = sub {
    return [option('mode', 'default', 'accept-edits', 'plan'), option('model', @models),
            option('thought_level', @levels)];
};
our %on = (
    'initialize' => sub {
        answer($_[0], {protocolVersion => 1, authMethods => [], agentCapabilities => {
            promptCapabilities => {image => JSON::PP::true, audio => JSON::PP::true}}});
    },
    'session/new' => sub { answer($_[0], {sessionId => $session, configOptions => $options->()}); },
    'session/set_config_option' => sub {
        my $p = $_[0]{params};
        $value{$p->{configId}} = $p->{value};
        ++$plans if $p->{value} eq 'plan';
        answer($_[0], {configOptions => $options->()});
    },
    'session/prompt' => sub {
        text('{"title":');
        text('"Bass"}');
        answer($_[0], {stopReason => 'end_turn'});
    });
# --- the test ---
CHANGES
# ---
while (my $line = <STDIN>) {
    if ($line =~ s/"data":"([A-Za-z0-9+\/=]*)"/"data":"(data)"/) {
        open(my $data, '>', "$T/data") or die;
        print $data $1;
        close($data);
    }
    print $log $line;
    my $message = $json->decode($line);
    my $function = $on{$message->{method} // 'answer'};
    $function->($message) if $function;
}
)perl";

/// Writes the program above with the Perl code `changes`. Returns its path.
inline std::string acpProgram(const TestFolder& folder, const std::string& changes = "") {
    std::string program = kAcpProgram;
    const std::string place = "CHANGES\n";
    program.replace(program.find(place), place.size(), changes + "\n");
    std::ofstream(folder / "acp.pl") << "our $T = '" << folder / "" << "';\n" << program;
    return folder / "acp.pl";
}

/// `agy acp` is this program. `agy conversations` writes its arguments into $T/clean and then does `clean`.
/// All other runs are the headless way and answer "headless".
inline std::string acpTool(const TestFolder& folder, const std::string& changes = "",
                           const std::string& clean = "") {
    acpProgram(folder, changes);
    return folder.script("if [ \"$1\" = conversations ]; then\n"
                         "echo \"$@\" >> $T/clean\n" +
                         clean +
                         "\nexit\nfi\n"
                         "if [ \"$1\" = acp ]; then\n"
                         "printf '%s\\n' \"$@\" > $T/arguments\n"
                         "pwd > $T/pwd\n"
                         "find . -type f | sort > $T/files\n"
                         "cp -R .agents $T/agents\n"
                         "exec /usr/bin/perl $T/acp.pl\nfi\n"
                         "cat > $T/headless\n" +
                         printText("headless"),
                         "echo 'gemini-4-neon  Neon'\necho 'gemini-4-orchestrator  Orchestra'\n"
                         "echo 'claude-5  Claude'");
}

/// Not a correct file, but it starts as one, and its base64 text is easy to find.
inline std::string clipBytes(std::size_t size = 1000) {
    std::string wav = "RIFF....WAVE";
    for (std::size_t i = 0; wav.size() < size; ++i)
        wav += static_cast<char>(i * 7 % 251);
    return wav;
}

inline std::shared_ptr<const AudioClip> makeClip(std::size_t size = 1000) {
    return std::make_shared<const AudioClip>(clipBytes(size));
}

inline ModelRequest requestWithClip(const std::string& model = "gemini-4-neon", std::size_t size = 1000) {
    ModelRequest request = makeRequest("PROMPT");
    request.system = "SYSTEM";
    request.schema = R"({"type":"object"})";
    request.model = model;
    request.clip = makeClip(size);
    return request;
}

/// The messages that the fake tool got.
inline std::vector<Json> messages(const TestFolder& folder) {
    std::vector<Json> list;
    for (const std::string& line : folder.lines("messages"))
        list.push_back(Json::parse(line));
    return list;
}
/// Their methods. An answer of GrooveLM is "answer".
inline std::vector<std::string> methods(const TestFolder& folder) {
    std::vector<std::string> list;
    for (const Json& message : messages(folder))
        list.push_back(message.value("method", "answer"));
    return list;
}

} // namespace octet::test
