/* Author: Abdul Wadud. JSAC GRASP revision, 2026-12-08. */
#include "ns3/core-module.h"
#include "ns3/oran-module.h"
#include "ns3/test.h"
#include "ns3/oran-scalar-compatibility.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <tuple>

using namespace ns3;

class ScalarWindowTest : public TestCase
{
  public:
    ScalarWindowTest() : TestCase("Scalar window matches exhaustive independent-set search") {}
  private:
    void DoRun() override
    {
        std::mt19937 rng(725);
        for (int trial = 0; trial < 300; ++trial)
        {
            const std::size_t n = 1 + rng() % 8;
            const double tolerance = (rng() % 5) * 0.25;
            std::vector<OranScalarProposal> p;
            for (std::size_t i = 0; i < n; ++i)
                p.push_back({(rng() % 20) * 0.25, static_cast<int>(rng() % 5), rng() % 10});
            auto selected = SelectOranScalarWindow(p, tolerance);
            std::tuple<std::size_t, int64_t, uint64_t> best{0, 0, 0};
            for (unsigned mask = 1; mask < (1u << n); ++mask)
            {
                bool valid = true;
                std::size_t count = 0; int64_t priority = 0; uint64_t fairness = 0;
                for (std::size_t i = 0; i < n; ++i)
                    if (mask & (1u << i))
                    {
                        ++count; priority += p[i].priority; fairness += p[i].fairness;
                        for (std::size_t j = 0; j < i; ++j)
                            if ((mask & (1u << j)) &&
                                std::abs(p[i].effectiveValue - p[j].effectiveValue) > tolerance)
                                valid = false;
                    }
                if (valid)
                    best = std::max(best, std::make_tuple(count, priority, fairness));
            }
            std::size_t count = 0; int64_t priority = 0; uint64_t fairness = 0, edges = 0;
            for (std::size_t i = 0; i < n; ++i)
            {
                if (selected.compatible[i])
                {
                    ++count; priority += p[i].priority; fairness += p[i].fairness;
                    const auto& representative = p[selected.representative];
                    NS_TEST_ASSERT_MSG_EQ((std::make_tuple(representative.priority, representative.fairness) >=
                                           std::make_tuple(p[i].priority, p[i].fairness)), true,
                                          "Representative violates priority/fairness order");
                }
                for (std::size_t j = 0; j < i; ++j)
                    if (std::abs(p[i].effectiveValue - p[j].effectiveValue) > tolerance)
                        ++edges;
            }
            NS_TEST_ASSERT_MSG_EQ((std::make_tuple(count, priority, fairness) == best), true,
                                  "Scalar solution differs from exhaustive optimum");
            NS_TEST_ASSERT_MSG_EQ(selected.incompatiblePairs, edges, "Wrong graph edge count");
            NS_TEST_ASSERT_MSG_EQ(selected.compatible[selected.representative], true,
                                  "Representative is outside the retained window");
        }
    }
};

static Ptr<OranNearRtRic>
CreateTestRic()
{
    auto helper = CreateObject<OranHelper>();
    helper->SetDataRepository("ns3::OranDataRepositorySqlite", "DatabaseFile", StringValue(":memory:"));
    helper->SetDefaultLogicModule("ns3::OranLmNoop");
    helper->SetConflictMitigationModule("ns3::OranCmmNoop");
    auto ric = helper->CreateNearRtRic();
    ric->Data()->Activate();
    return ric;
}

class TimestampedEnergyTest : public TestCase
{
  public:
    TimestampedEnergyTest() : TestCase("ES uses per-node report intervals and skips stale/reset observations") {}
  private:
    void DoRun() override
    {
        auto ric = CreateTestRic();
        auto data = ric->Data();
        auto a = data->RegisterNodeNrGnb(1, 1);
        auto b = data->RegisterNodeNrGnb(2, 2);
        auto c = data->RegisterNodeNrGnb(3, 3);
        auto lm = CreateObject<OranLmNr2NrEnergySaving>();
        lm->SetAttribute("NearRtRic", PointerValue(ric));
        lm->SetAttribute("UseTimestampedEnergy", BooleanValue(true));
        lm->SetAttribute("TargetPowerW", DoubleValue(80));
        lm->SetAttribute("LmIntervalSec", DoubleValue(0.5));
        lm->Activate();
        NS_TEST_ASSERT_MSG_EQ(lm->Run().size(), 0, "Absent readings must not create commands");
        data->SaveNrEnergyRemaining(a, Seconds(0), 1000);
        data->SaveNrEnergyRemaining(b, Seconds(0), 2000);
        NS_TEST_ASSERT_MSG_EQ(lm->Run().size(), 0, "First report is a baseline");
        Simulator::Schedule(Seconds(0.5), [&, lm]() {
            NS_TEST_ASSERT_MSG_EQ(lm->Run().size(), 0, "Half-second stale report generated an action");
        });
        Simulator::Schedule(Seconds(1), [&, lm]() {
            data->SaveNrEnergyRemaining(a, Seconds(1), 940);
            data->SaveNrEnergyRemaining(b, Seconds(1), 1880);
            auto commands = lm->Run();
            NS_TEST_ASSERT_MSG_EQ(commands.size(), 2, "Expected two independent observations");
            for (auto cmd : commands)
            {
                double expected = cmd->GetTargetE2NodeId() == a ? 1.0 : -1.0;
                NS_TEST_ASSERT_MSG_EQ_TOL(cmd->GetObject<OranCommandNr2NrTxPower>()->GetPowerDeltaDb(),
                    expected, 1e-9, "60 J/1 s must be 60 W, not 120 W");
            }
            NS_TEST_ASSERT_MSG_EQ(lm->Run().size(), 0, "Repeated invocation reused a report");
        });
        Simulator::Schedule(Seconds(3), [&, lm]() {
            data->SaveNrEnergyRemaining(a, Seconds(3), 820); // Missing report: 120 J / 2 s.
            data->SaveNrEnergyRemaining(b, Seconds(3), 3000); // Recharge/reset.
            data->SaveNrEnergyRemaining(c, Seconds(3), 400); // First observation of late node.
            auto commands = lm->Run();
            NS_TEST_ASSERT_MSG_EQ(commands.size(), 1, "Reset and new node must be skipped");
            if (!commands.empty())
            {
                NS_TEST_ASSERT_MSG_EQ(commands[0]->GetTargetE2NodeId(), a, "Wrong node after report gap");
                NS_TEST_ASSERT_MSG_EQ_TOL(commands[0]->GetObject<OranCommandNr2NrTxPower>()->GetPowerDeltaDb(),
                    1.0, 1e-9, "Skipped source reports must extend the energy interval");
            }
        });
        Simulator::Schedule(Seconds(4), [&, lm]() {
            data->SaveNrEnergyRemaining(c, Seconds(4), 340);
            auto commands = lm->Run();
            NS_TEST_ASSERT_MSG_EQ(commands.size(), 1, "A late node needs its own baseline");
            if (!commands.empty())
                NS_TEST_ASSERT_MSG_EQ(commands[0]->GetTargetE2NodeId(), c, "Cross-node energy history");
        });
        Simulator::Run();
        data->Deactivate();
        Simulator::Destroy();
    }
};

class IcicMeasurementTest : public TestCase
{
  public:
    IcicMeasurementTest() : TestCase("ICIC targets measured neighbor once and skips absent/weak evidence") {}
  private:
    void DoRun() override
    {
        auto ric = CreateTestRic();
        auto data = ric->Data();
        auto serving = data->RegisterNodeNrGnb(1, 1);
        auto neighbor = data->RegisterNodeNrGnb(2, 2);
        auto lm = CreateObject<OranLmNr2NrInterferenceCoordination>();
        lm->SetAttribute("NearRtRic", PointerValue(ric));
        lm->Activate();
        NS_TEST_ASSERT_MSG_EQ(lm->Run().size(), 0, "Missing evidence must not create commands");
        for (uint64_t index = 0; index < 2; ++index)
        {
            auto ue = data->RegisterNodeNrUe(10 + index, 100 + index);
            data->SaveNrUeCellInfo(ue, 1, index + 1, Seconds(0));
            data->SaveNrUeAppDemand(ue, Seconds(0), 1.0);
            data->SaveNrUeRsrpRsrq(ue, Seconds(0), index + 1, 1, -95, 0, true, 0);
            data->SaveNrUeRsrpRsrq(ue, Seconds(0), index + 1, 2, -98, 0, false, 0);
        }
        auto commands = lm->Run();
        NS_TEST_ASSERT_MSG_EQ(commands.size(), 1, "Victims must not multiply the same cell reduction");
        if (commands.size() == 1)
        {
            NS_TEST_ASSERT_MSG_EQ(commands[0]->GetTargetE2NodeId(), neighbor, "ICIC reduced the victim cell");
            auto txp = commands[0]->GetObject<OranCommandNr2NrTxPower>();
            NS_TEST_ASSERT_MSG_EQ_TOL(txp->GetPowerDeltaDb(), -1.0, 1e-9, "Wrong reduction");
        }
        lm->SetAttribute("NeighborMarginDb", DoubleValue(1.0));
        NS_TEST_ASSERT_MSG_EQ(lm->Run().size(), 0, "Weak relative neighbor evidence must not trigger ICIC");
        (void)serving;
        data->Deactivate();
        Simulator::Destroy();
    }
};

class GraphActuationTest : public TestCase
{
  public:
    GraphActuationTest() : TestCase("Three-writer Stage 1 coalesces compatible deltas and isolates cells") {}
  private:
    void DoRun() override
    {
        auto ric = CreateTestRic();
        auto a = ric->Data()->RegisterNodeNrGnb(1, 1);
        auto b = ric->Data()->RegisterNodeNrGnb(2, 2);
        auto cmm = CreateObject<OranCmmConflictTriageNr>();
        cmm->SetAttribute("NearRtRic", PointerValue(ric));
        cmm->SetAttribute("Method", StringValue("proactive-gate"));
        cmm->SetAttribute("EnableScalarTxPowerStage1", BooleanValue(true));
        cmm->SetAttribute("EnableStage2", BooleanValue(false));
        cmm->SetTxPowerStateReader([](uint64_t) { return 35.0; });
        std::map<std::tuple<std::string, bool>, std::vector<Ptr<OranCommand>>> batch;
        auto add = [&](const std::string& role, uint64_t cell, double delta) {
            auto cmd = CreateObject<OranCommandNr2NrTxPower>();
            cmd->SetAttribute("TargetE2NodeId", UintegerValue(cell));
            cmd->SetAttribute("PowerDeltaDb", DoubleValue(delta));
            batch[{role, false}].push_back(cmd);
        };
        add("EnergySaving", a, -1.0);
        add("InterferenceCoordination", a, -1.0);
        add("CoverageCapacity", a, 1.0);
        add("CoverageCapacity", b, 1.0);
        auto result = cmm->Filter(batch);
        NS_TEST_ASSERT_MSG_EQ(result.size(), 2, "Expected one command per independent target");
        for (auto cmd : result)
        {
            auto txp = cmd->GetObject<OranCommandNr2NrTxPower>();
            NS_TEST_ASSERT_MSG_EQ_TOL(txp->GetPowerDeltaDb(),
                                      (cmd->GetTargetE2NodeId() == a ? -1.0 : 1.0),
                                      1e-9, "Compatible negative deltas were compounded or wrong window won");
        }
        // At the lower bound the two negative requests resolve to the same
        // achievable zero change; a competing positive request remains distinct.
        cmm->SetTxPowerStateReader([](uint64_t) { return 0.0; });
        result = cmm->Filter(batch);
        for (auto cmd : result)
            if (cmd->GetTargetE2NodeId() == a)
                NS_TEST_ASSERT_MSG_EQ_TOL(cmd->GetObject<OranCommandNr2NrTxPower>()->GetPowerDeltaDb(),
                                          0.0, 1e-9, "Stage 1 did not resolve physical clamping");
        ric->Data()->Deactivate();
        Simulator::Destroy();
    }
};

class EmptyCsvHeaderTest : public TestCase
{
  public:
    EmptyCsvHeaderTest() : TestCase("CSV headers are visible before any decision or object destruction") {}
  private:
    void DoRun() override
    {
        auto cmm = CreateObject<OranCmmConflictTriageNr>();
        for (const std::string attribute : {"GateDecisionLogFile", "Stage1LogFile",
                                           "CommandAuditLogFile", "ConflictLogFile",
                                           "TriageDecisionLogFile"})
        {
            const auto path = CreateTempDirFilename(attribute + ".csv");
            cmm->SetAttribute(attribute, StringValue(path));
            std::ifstream input(path);
            std::string header;
            std::getline(input, header);
            NS_TEST_ASSERT_MSG_EQ(header.empty(), false,
                                  "A no-event CSV lost its buffered header: " << attribute);
        }
    }
};

class GraspScenarioTestSuite : public TestSuite
{
  public:
    GraspScenarioTestSuite() : TestSuite("oran-grasp-scenario", Type::UNIT)
    {
        AddTestCase(new EmptyCsvHeaderTest, TestCase::Duration::QUICK);
        AddTestCase(new ScalarWindowTest, TestCase::Duration::QUICK);
        AddTestCase(new IcicMeasurementTest, TestCase::Duration::QUICK);
        AddTestCase(new TimestampedEnergyTest, TestCase::Duration::QUICK);
        AddTestCase(new GraphActuationTest, TestCase::Duration::QUICK);
    }
};
static GraspScenarioTestSuite g_graspScenarioTestSuite;
