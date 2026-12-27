# NIST-developed software is provided by NIST as a public service. You may use,
# copy and distribute copies of the software in any medium, provided that you
# keep intact this entire notice. You may improve,modify and create derivative
# works of the software or any portion of the software, and you may copy and
# distribute such modifications or works. Modified works should carry a notice
# stating that you changed the software and should note the date and nature of
# any such change. Please explicitly acknowledge the National Institute of
# Standards and Technology as the source of the software.
#
# NIST-developed software is expressly provided "AS IS." NIST MAKES NO
# WARRANTY OF ANY KIND, EXPRESS, IMPLIED, IN FACT OR ARISING BY OPERATION OF
# LAW, INCLUDING, WITHOUT LIMITATION, THE IMPLIED WARRANTY OF
# MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE, NON-INFRINGEMENT
# AND DATA ACCURACY. NIST NEITHER REPRESENTS NOR WARRANTS THAT THE
# OPERATION OF THE SOFTWARE WILL BE UNINTERRUPTED OR ERROR-FREE, OR THAT
# ANY DEFECTS WILL BE CORRECTED. NIST DOES NOT WARRANT OR MAKE ANY
# REPRESENTATIONS REGARDING THE USE OF THE SOFTWARE OR THE RESULTS THEREOF,
# INCLUDING BUT NOT LIMITED TO THE CORRECTNESS, ACCURACY, RELIABILITY,
# OR USEFULNESS OF THE SOFTWARE.
#
# You are solely responsible for determining the appropriateness of using and
# distributing the software and you assume all risks associated with its use,
# including but not limited to the risks and costs of program errors,
# compliance with applicable laws, damage to or loss of data, programs or
# equipment, and the unavailability or interruption of operation. This
# software is not intended to be used in any situation where a failure could
# cause risk of injury or damage to property. The software developed by NIST
# employees is not subject to copyright protection within the United States.

build_lib_example(
  NAME oran-data-repository-example
  SOURCE_FILES oran-data-repository-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
)

build_lib_example(
  NAME oran-keep-alive-example
  SOURCE_FILES oran-keep-alive-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libmobility}
)

build_lib_example(
  NAME oran-lte-2-lte-distance-handover-example
  SOURCE_FILES oran-lte-2-lte-distance-handover-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
)

build_lib_example(
  NAME oran-lte-2-lte-distance-handover-helper-example
  SOURCE_FILES oran-lte-2-lte-distance-handover-helper-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
)

build_lib_example(
  NAME oran-lte-2-lte-distance-handover-lm-processing-delay-example
  SOURCE_FILES oran-lte-2-lte-distance-handover-lm-processing-delay-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
)

build_lib_example(
  NAME oran-lte-2-lte-distance-handover-lm-query-trigger-example
  SOURCE_FILES oran-lte-2-lte-distance-handover-lm-query-trigger-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
)

build_lib_example(
  NAME oran-random-walk-example
  SOURCE_FILES oran-random-walk-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libmobility}
)

build_lib_example(
  NAME oran-multiple-net-devices-example
  SOURCE_FILES oran-multiple-net-devices-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libmobility}
    ${libnetwork}
    ${liblte}
)

build_lib_example(
  NAME oran-lte-2-lte-ml-handover-example
  SOURCE_FILES oran-lte-2-lte-ml-handover-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
)

build_lib_example(
  NAME oran-lte-2-lte-rsrp-handover-lm-example
  SOURCE_FILES oran-lte-2-lte-rsrp-handover-lm-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
)

build_lib_example(
  NAME oran-lte-2-lte-energy-saving-example
  SOURCE_FILES oran-lte-2-lte-energy-saving-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
    ${libenergy}
)

build_lib_example(
  NAME oran-lte-2-lte-es-mro-conflict-mitigation-example
  SOURCE_FILES oran-lte-2-lte-es-mro-conflict-mitigation-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
    ${libenergy}
)

build_lib_example(
  NAME oran-dublin-es-mro-kpi-example
  SOURCE_FILES oran-dublin-es-mro-kpi-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
    ${libenergy}
)

build_lib_example(
  NAME oran-lte-2-lte-mlb-example
  SOURCE_FILES oran-lte-2-lte-mlb-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
)

build_lib_example(
  NAME oran-lte-2-lte-cco-example
  SOURCE_FILES oran-lte-2-lte-cco-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
)

build_lib_example(
  NAME oran-lte-2-lte-four-xapp-conflict-example
  SOURCE_FILES oran-lte-2-lte-four-xapp-conflict-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
    ${libenergy}
)

build_lib_example(
  NAME oran-lte-2-lte-proactive-conflict-example
  SOURCE_FILES oran-lte-2-lte-proactive-conflict-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
    ${libenergy}
)

build_lib_example(
  NAME oran-lte-2-lte-dublin-four-xapp-example
  SOURCE_FILES oran-lte-2-lte-dublin-four-xapp-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${liblte}
    ${libmobility}
    ${libenergy}
)

build_lib_example(
  NAME oran-nr-2-nr-rsrp-handover-example
  SOURCE_FILES oran-nr-2-nr-rsrp-handover-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

build_lib_example(
  NAME oran-nr-2-nr-energy-saving-example
  SOURCE_FILES oran-nr-2-nr-energy-saving-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libenergy}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

build_lib_example(
  NAME oran-nr-2-nr-distance-handover-example
  SOURCE_FILES oran-nr-2-nr-distance-handover-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libinternet}
    ${libpoint-to-point}
)

build_lib_example(
  NAME oran-nr-2-nr-distance-handover-helper-example
  SOURCE_FILES oran-nr-2-nr-distance-handover-helper-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libinternet}
    ${libpoint-to-point}
)

build_lib_example(
  NAME oran-nr-2-nr-distance-handover-lm-processing-delay-example
  SOURCE_FILES oran-nr-2-nr-distance-handover-lm-processing-delay-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libinternet}
    ${libpoint-to-point}
)

build_lib_example(
  NAME oran-nr-2-nr-distance-handover-lm-query-trigger-example
  SOURCE_FILES oran-nr-2-nr-distance-handover-lm-query-trigger-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libinternet}
    ${libpoint-to-point}
)

build_lib_example(
  NAME oran-nr-2-nr-multiple-net-devices-example
  SOURCE_FILES oran-nr-2-nr-multiple-net-devices-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

build_lib_example(
  NAME oran-nr-2-nr-mlb-example
  SOURCE_FILES oran-nr-2-nr-mlb-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

build_lib_example(
  NAME oran-nr-2-nr-cco-example
  SOURCE_FILES oran-nr-2-nr-cco-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

build_lib_example(
  NAME oran-nr-2-nr-es-mro-conflict-mitigation-example
  SOURCE_FILES oran-nr-2-nr-es-mro-conflict-mitigation-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libenergy}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

build_lib_example(
  NAME oran-nr-2-nr-four-xapp-conflict-example
  SOURCE_FILES oran-nr-2-nr-four-xapp-conflict-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libenergy}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

build_lib_example(
  NAME oran-nr-2-nr-proactive-conflict-example
  SOURCE_FILES oran-nr-2-nr-proactive-conflict-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libenergy}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

build_lib_example(
  NAME oran-nr-dublin-es-mro-kpi-example
  SOURCE_FILES oran-nr-dublin-es-mro-kpi-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libenergy}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

# IEEE JSAC GRASP paper: canonical simulation driver.
build_lib_example(
  NAME oran-nr-jsac-grasp-simulation
  SOURCE_FILES oran-nr-jsac-grasp-simulation.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libenergy}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)


# Legacy entry point retained for existing campaign scripts.
build_lib_example(
  NAME oran-nr-2-nr-dublin-four-xapp-example
  SOURCE_FILES oran-nr-2-nr-dublin-four-xapp-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libenergy}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)

build_lib_example(
  NAME oran-nr-2-nr-dublin-four-xapp-stress-example
  SOURCE_FILES oran-nr-2-nr-dublin-four-xapp-stress-example.cc
  LIBRARIES_TO_LINK
    ${liboran}
    ${libnetwork}
    ${libnr}
    ${libmobility}
    ${libenergy}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)
