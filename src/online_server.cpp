#include "online_session.hpp"
#include <charconv>
#include <chrono>
#include <csignal>
#include <iostream>
#include <thread>

namespace {
volatile std::sig_atomic_t running=1;
void stop(int) {running=0;}
}
int main(int argc,char** argv) {
    std::string bind="0.0.0.0";
    unsigned port=fz::onlineDefaultPort;
    for (int i=1;i<argc;++i) {
        std::string_view flag=argv[i];
        if (flag=="--help" || flag=="-h") {
            std::cout<<"Usage: forzageddon-server [--bind ADDRESS] [--port PORT]\n"
                       "Hosts up to "<<fz::onlineCapacity<<" drivers in free roam and the four Cardiff race lobbies.\n";
            return 0;
        }
        if (flag=="--bind" && i+1<argc) {bind=argv[++i];continue;}
        if (flag=="--port" && i+1<argc) {
            std::string_view value=argv[++i];
            auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),port);
            if (error==std::errc{} && end==value.data()+value.size() && port<=65535) continue;
        }
        std::cerr<<"Invalid server option. Use --help for usage.\n";
        return 2;
    }
    try {
        fz::OnlineServer server(bind,static_cast<std::uint16_t>(port));
        std::signal(SIGINT,stop);std::signal(SIGTERM,stop);
        std::cout<<"Forzageddon online server listening on "<<bind<<':'<<server.port()
                 <<" UDP ("<<fz::onlineCapacity<<" drivers, protocol "<<fz::onlineProtocolVersion<<")"<<std::endl;
        while (running) {server.poll();std::this_thread::sleep_for(std::chrono::milliseconds(4));}
    } catch (const std::exception& e) {std::cerr<<"Server error: "<<e.what()<<'\n';return 1;}
}
