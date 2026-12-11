# pstore-index-stats

This tool is used to dump (as [comma-separated-values](https://en.wikipedia.org/wiki/Comma-separated_values)) a small collection of statistics which can be useful to understand and evaluate the state of the various indices in a pstore file.

Example output:

    name,branching-factor,mean-leaf-depth,max-depth,size,full-branches,delta-branches,mean-chain,max-chain,branch-bytes
    write,5.33333,2.35714,3,14,2,1,2,2,120

For each index it computes the following:

| Statistic       | Description |
| --------------- | ----------- |
| Branching Factor | The [branching factor](https://en.wikipedia.org/wiki/Branching_factor) is the average number of children at each internal node (the node’s out-degree). Larger numbers for this statistic tend to indicate that, on average, fewer internal nodes must be visited when finding a specific key. |
| Mean Leaf Depth | The mean number of nodes that must be visited when locating a specific key. Smaller numbers indicate a shorter average search path.
| Max Depth       | The maximum number of nodes that must be visited when locating a specific key. Together with the mean depth, this conveys an impression of how well balanced the tree is. This value should not be too much greater than the mean leaf depth.
| Size            | The number of leaves in the index. |
| Full Branches   | The number of branches that are stored as complete records. |
| Delta Branches  | The number of branches that are stored as a set of changes (a “delta”) to an earlier record of the same branch. |
| Mean Chain      | The mean number of delta records that must be read, in addition to a full record, to construct a delta branch. Zero if there are no delta branches. |
| Max Chain       | The longest chain of delta records behind any delta branch. |
| Branch Bytes    | The number of bytes occupied by the branch records (full and delta) that make up the index. The earlier records that a delta refers to are not counted. |
