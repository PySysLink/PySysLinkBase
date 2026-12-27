#ifndef SRC_BLOCK_EVENTS_HANDLER
#define SRC_BLOCK_EVENTS_HANDLER

#include "BlockEvents/BlockEvent.h"
#include "BlockEvents/ValueUpdateBlockEvent.h"
#include "IBlockEventsHandler.h"
#include <memory>
#include <functional>
#include <vector>

namespace PySysLinkBase
{
    class BlockEventsHandler : public IBlockEventsHandler
    {
        private:
        std::vector<std::function<void (std::shared_ptr<ValueUpdateBlockEvent>)>> valueUpdateBlockEventCallbacks;
        std::vector<std::function<void (std::shared_ptr<StopSimulationBlockEvent>)>> stopSimulationBlockEventCallbacks;

        public:

        BlockEventsHandler();

        void BlockEventCallback(const std::shared_ptr<BlockEvent> blockEvent) const;

        void RegisterValueUpdateBlockEventCallback(std::function<void (std::shared_ptr<ValueUpdateBlockEvent>)> callback);
        void RegisterStopSimulationBlockEventCallback(std::function<void (std::shared_ptr<StopSimulationBlockEvent>)> callback) override;
    };
} // namespace PySysLinkBase

#endif /* SRC_BLOCK_EVENTS_HANDLER */
