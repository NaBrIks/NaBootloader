#pragma once

#include <NaWServer/route.h>

namespace nb::web
{
    extern NaWServer::Route partition_list;
    extern NaWServer::Route partition_download;
    extern NaWServer::Route partition_write;
    extern NaWServer::Route partition_erase;
    extern NaWServer::Route layout_download;
    extern NaWServer::Route layout_write;
    bool partitionOperationBusy();
    bool partitionLayoutPublished();
    bool startPartitions();
}
