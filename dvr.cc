#include <iostream>
#include <vector>
#include <string>
#include <algorithm>
#include <iomanip>
#include <sstream>

using namespace std;

#define INF 9999 // Represents infinity

// --- Helper Function to Print Routing Tables ---
void printRoutingTables(const vector<vector<int>>& routingTable, const vector<vector<int>>& nextHop, int routerCount, int round) {
    cout << "--- Round " << round << " ---" << endl;
    cout << "+----------+";
    for (int i = 0; i < routerCount; ++i) cout << "------------+";
    cout << endl;
    cout << "| From/To  |";
    for (int i = 0; i < routerCount; ++i) {
        cout << "     " << (char)('A' + i) << "      |";
    }
    cout << endl;
    cout << "+----------+";
    for (int i = 0; i < routerCount; ++i) cout << "------------+";
    cout << endl;
    for (int i = 0; i < routerCount; ++i) {
        cout << "| From " << (char)('A' + i) << "   |";
        for (int j = 0; j < routerCount; ++j) {
            stringstream ss;
            if (routingTable[i][j] >= INF) {
                ss << "inf, -";
            } else {
                char nextNode = (nextHop[i][j] == -1) ? '-' : (char)('A' + nextHop[i][j]);
                ss << routingTable[i][j] << " (via " << nextNode << ")";
            }
            cout << left << setw(12) << (" " + ss.str()) << "|";
        }
        cout << endl;
    }
    cout << "+----------+";
    for (int i = 0; i < routerCount; ++i) cout << "------------+";
    cout << "\n" << endl;
}

int main() {
    const int routerCount = 4;
    // Network topology (direct link costs)
    vector<vector<int>> linkCosts = {
        {0,   1,   3,   INF},
        {1,   0,   1,   1  },
        {3,   1,   0,   2  },
        {INF, 1,   2,   0  }
    };
    // Routers' initial knowledge is just the direct link costs.
    vector<vector<int>> routingTable = linkCosts;
    vector<vector<int>> nextHop(routerCount, vector<int>(routerCount, -1));
    for (int i = 0; i < routerCount; ++i) {
        for (int j = 0; j < routerCount; ++j) {
            if (linkCosts[i][j] != INF && i != j) {
                nextHop[i][j] = j;
            }
        }
    }
    cout << "Initial state of routing tables:" << endl;
    printRoutingTables(routingTable, nextHop, routerCount, 0);

    // Initial Convergence: Exchange information until tables stabilize.
    int round = 0;
    bool tableChanged = true;
    while (tableChanged) {
        tableChanged = false;
        round++;
        vector<vector<int>> oldTable = routingTable;
        for (int router = 0; router < routerCount; ++router) {
            for (int dest = 0; dest < routerCount; ++dest) {
                for (int neighbor = 0; neighbor < routerCount; ++neighbor) {
                    if (linkCosts[router][neighbor] != INF && router != neighbor) {
                        // Bellman-Ford update
                        int newCost = linkCosts[router][neighbor] + oldTable[neighbor][dest];
                        if (newCost < routingTable[router][dest]) {
                            routingTable[router][dest] = newCost;
                            nextHop[router][dest] = neighbor;
                            tableChanged = true;
                        }
                    }
                }
            }
        }
        printRoutingTables(routingTable, nextHop, routerCount, round);
        if (round > 10) break;
    }
    cout << "Tables have converged in " << round << " rounds." << endl;

    // Link Failure Simulation
    cout << "\n=============================================" << endl;
    cout << "Simulating link failure between B and D..." << endl;
    cout << "=============================================\n" << endl;
    linkCosts[1][3] = INF;
    linkCosts[3][1] = INF;
    routingTable[1][3] = INF; nextHop[1][3] = -1;
    routingTable[3][1] = INF; nextHop[3][1] = -1;
    printRoutingTables(routingTable, nextHop, routerCount, round);

    // Re-convergence with Split Horizon
    cout << "--- Applying Split Horizon ---" << endl;
    tableChanged = true;
    while (tableChanged) {
        tableChanged = false;
        round++;
        vector<vector<int>> oldTable = routingTable;
        vector<vector<int>> oldNextHop = nextHop;
        for (int router = 0; router < routerCount; ++router) {
            for (int dest = 0; dest < routerCount; ++dest) {
                for (int neighbor = 0; neighbor < routerCount; ++neighbor) {
                    if (linkCosts[router][neighbor] != INF && router != neighbor) {
                        // Split Horizon Rule: Ignore path if neighbor's path is back through you.
                        if (oldNextHop[neighbor][dest] == router) {
                            continue;
                        }
                        int newCost = linkCosts[router][neighbor] + oldTable[neighbor][dest];
                        if (newCost < routingTable[router][dest]) {
                            routingTable[router][dest] = newCost;
                            nextHop[router][dest] = neighbor;
                            tableChanged = true;
                        }
                    }
                }
            }
        }
        printRoutingTables(routingTable, nextHop, routerCount, round);
        if (round > 20) break;
    }
    cout << "Tables have re-stabilized after link failure with Split Horizon." << endl;
    return 0;
}