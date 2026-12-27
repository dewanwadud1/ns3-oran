/* Author: Abdul Wadud. JSAC GRASP revision, 2026-12-08. */
#ifndef ORAN_LM_NR_2_NR_INTERFERENCE_COORDINATION_H
#define ORAN_LM_NR_2_NR_INTERFERENCE_COORDINATION_H
#include "oran-lm.h"

namespace ns3
{
/**
 * Measurement-driven ICIC heuristic. A strong measured non-serving cell near
 * an active UE is an interference-risk proxy, not a measured SINR diagnosis.
 * Requests at most one bounded TxPower reduction per interfering cell/cycle.
 * It has no access to other xApps' policies or GRASP admission decisions.
 */
class OranLmNr2NrInterferenceCoordination : public OranLm
{
  public:
    static TypeId GetTypeId();
    OranLmNr2NrInterferenceCoordination();
    std::vector<Ptr<OranCommand>> Run() override;

  private:
    double m_neighborMarginDb;
    double m_minNeighborRsrpDbm;
    double m_stepDb;
    double m_victimMaxRsrpDbm;
};
} // namespace ns3
#endif
