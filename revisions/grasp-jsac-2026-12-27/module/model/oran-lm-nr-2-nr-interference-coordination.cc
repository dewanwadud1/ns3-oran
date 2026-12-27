/* Author: Abdul Wadud. JSAC GRASP revision, 2026-12-08. */
#include "oran-lm-nr-2-nr-interference-coordination.h"
#include "oran-command-nr-2-nr-tx-power.h"
#include "oran-data-repository.h"
#include "oran-near-rt-ric.h"
#include "ns3/abort.h"
#include "ns3/double.h"
#include "ns3/log.h"
#include "ns3/simulator.h"
#include "ns3/uinteger.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

namespace ns3
{
NS_LOG_COMPONENT_DEFINE("OranLmNr2NrInterferenceCoordination");
NS_OBJECT_ENSURE_REGISTERED(OranLmNr2NrInterferenceCoordination);

TypeId
OranLmNr2NrInterferenceCoordination::GetTypeId()
{
    static TypeId tid = TypeId("ns3::OranLmNr2NrInterferenceCoordination")
        .SetParent<OranLm>()
        .AddConstructor<OranLmNr2NrInterferenceCoordination>()
        .AddAttribute("NeighborMarginDb", "Consider a neighbor within this many dB of serving RSRP.",
                      DoubleValue(6.0), MakeDoubleAccessor(&OranLmNr2NrInterferenceCoordination::m_neighborMarginDb),
                      MakeDoubleChecker<double>(0.0))
        .AddAttribute("MinNeighborRsrpDbm", "Minimum neighbor RSRP for an interference-risk proposal.",
                      DoubleValue(-110.0), MakeDoubleAccessor(&OranLmNr2NrInterferenceCoordination::m_minNeighborRsrpDbm),
                      MakeDoubleChecker<double>())
        .AddAttribute("StepSize", "TxPower reduction in dB, once per target cell per cycle.",
                      DoubleValue(1.0), MakeDoubleAccessor(&OranLmNr2NrInterferenceCoordination::m_stepDb),
                      MakeDoubleChecker<double>(0.001, 3.0))
        .AddAttribute("VictimMaxRsrpDbm", "Only protect serving links at or below this RSRP.",
                      DoubleValue(-85.0), MakeDoubleAccessor(&OranLmNr2NrInterferenceCoordination::m_victimMaxRsrpDbm),
                      MakeDoubleChecker<double>());
    return tid;
}

OranLmNr2NrInterferenceCoordination::OranLmNr2NrInterferenceCoordination()
{
    m_name = "OranLmNr2NrInterferenceCoordination";
}

std::vector<Ptr<OranCommand>>
OranLmNr2NrInterferenceCoordination::Run()
{
    std::vector<Ptr<OranCommand>> commands;
    if (!m_active)
        return commands;
    NS_ABORT_MSG_IF(!m_nearRtRic, "ICIC requires a Near-RT RIC");
    auto data = m_nearRtRic->Data();
    std::map<uint16_t, uint64_t> cellToE2;
    for (auto id : data->GetNrGnbE2NodeIds())
    {
        bool found; uint16_t cell;
        std::tie(found, cell) = data->GetNrGnbCellInfo(id);
        if (found)
            cellToE2[cell] = id;
    }
    std::set<uint16_t> proposedCells;
    for (auto ue : data->GetNrUeE2NodeIds())
    {
        bool found; uint16_t servingCell, rnti;
        std::tie(found, servingCell, rnti) = data->GetNrUeCellInfo(ue);
        if (!found || data->GetNrUeAppDemand(ue) <= 0.0)
            continue;
        auto measurements = data->GetNrUeRsrpRsrq(ue);
        double servingRsrp = -std::numeric_limits<double>::infinity();
        uint8_t servingCarrier = 0;
        for (const auto& m : measurements)
        {
            if (std::get<1>(m) == servingCell && std::get<4>(m) &&
                std::isfinite(std::get<2>(m)) && std::get<2>(m) > servingRsrp)
            {
                servingRsrp = std::get<2>(m);
                servingCarrier = std::get<5>(m);
            }
        }
        if (!std::isfinite(servingRsrp) || servingRsrp > m_victimMaxRsrpDbm)
            continue;
        uint16_t neighborCell = 0;
        double neighborRsrp = -std::numeric_limits<double>::infinity();
        for (const auto& m : measurements)
        {
            const auto cell = std::get<1>(m);
            const double rsrp = std::get<2>(m);
            if (cell != servingCell && !std::get<4>(m) &&
                std::get<5>(m) == servingCarrier && cellToE2.count(cell) &&
                std::isfinite(rsrp) && rsrp > neighborRsrp)
            {
                neighborCell = cell;
                neighborRsrp = rsrp;
            }
        }
        if (!neighborCell || neighborRsrp < m_minNeighborRsrpDbm ||
            servingRsrp - neighborRsrp > m_neighborMarginDb ||
            !proposedCells.insert(neighborCell).second)
            continue;
        auto cmd = CreateObject<OranCommandNr2NrTxPower>();
        cmd->SetAttribute("TargetE2NodeId", UintegerValue(cellToE2.at(neighborCell)));
        cmd->SetAttribute("PowerDeltaDb", DoubleValue(-m_stepDb));
        data->LogCommandLm(m_name, cmd);
        commands.push_back(cmd);
        std::ostringstream msg;
        msg << "[ICIC] t=" << Simulator::Now().GetSeconds()
            << " victim_ue=" << ue << " victim_cell=" << servingCell
            << " target_cell=" << neighborCell << " target_e2=" << cellToE2.at(neighborCell)
            << " serving_rsrp_dbm=" << servingRsrp << " neighbor_rsrp_dbm=" << neighborRsrp
            << " delta_db=" << -m_stepDb << " evidence=neighbor-rsrp-proxy";
        data->LogActionLm(m_name, msg.str());
        NS_LOG_INFO(msg.str());
        std::cout << msg.str() << "\n";
    }
    return commands;
}
} // namespace ns3
