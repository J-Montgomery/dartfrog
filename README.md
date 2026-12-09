# Dartfrog: C++ Logic Programming DSL
## What Is It?

Dartfrog is a header-only library implementing Datalog as a compile-time DSL for C++, loosely inspired by the [Datafrog](https://github.com/rust-lang/datafrog) and [Ascent](https://github.com/s-arash/ascent) crates.

## Examples

### Dartfrog

Transitive closure

```cpp
#include <datalog.hpp>


Datalog dl;
Predicate<int, 2> Edge(dl), Path(dl);

std::vector<std::array<int, 2>> edges = {{1, 2}, {2, 3}};
Edge.insert(rel<int>(edges));

DL_RULE(dl, (x, y, z), path(x, y) <= edge(x, y));
DL_RULE(dl, (x, y, z), path(x, z) <= path(x, y), edge(y, z));
dl.solve();

auto result = Path.extract();
```


Compute sales data

```
Datalog dl;
Predicate<int, 2> sales(dl), total_sales(dl);

sales.insert(rel<int>(sales_data));

DL_RULE(dl, (group, value, total),
    total_sales(group, total) <=
        sales(group, value),
        value >= 10,
        group_by<total, value, group>([](std::span<const int> values) {
            return std::accumulate(values.begin(), values.end(), 0);
        }
));

dl.solve();
auto sales = total_sales.extract();
```



Compute access controls:

```
Datalog dl;
Predicate <std::string, 2> user_role(dl), role_perm(dl), resource_type(dl);
Predicate<std::string, 3> can_write_doc(dl);


// insert data

DL_RULE(dl, (user, role, perm, resource, rtype),
            can_write_doc(user, perm, resource) <=
                user_role(user, role),
                role_perm(role, perm),
                resource_type(resource, rtype),
                perm == "write",
                rtype == "doc");

dl.solve();
auto writers = can_write_doc.extract();
```



## Build it

```bash
cmake -G "Unix Makefiles" -B bin
cmake --build bin
ctest --test-dir bin
```



### Translating Datalog into Dartfrog DSL

Let's translate the datalog rule `head(VAR1, VAR2) :- foo(VAR1), bar(VAR2).`

First you must instantiate a `Datalog` query object. This will act as the executable program we'll add rules to. For example:

```cpp
#include <datalog.hpp>

Datalog dl;
```

You'll also need to declare variables, which can be done with the `DL_VARS()` macro:

```cpp
DL_VARS(VAR1, VAR2);
```

Or using an inline declaration like

```
DL_RULE(dl, (VAR1, VAR2), foo(VAR1, VAR2) <= bar(VAR1, VAR2), VAR1 < 3);
```

Both of these are syntactic sugar for the manual equivalent:

```cpp
Var<0> VAR1;
Var<1> VAR2;
```

Note that Dartfrog relaxes some of the lexical scoping of standard Datalog. Datalog variables are placeholder names unified during computation and isolated to each rule. This is also true of Dartfrog variables declared inline, but the other two declaration styles have block scoping.

Each Dartfrog variable is a named wrapper over a column index and can be reused between expressions. Variable use projects the indexed columns from the body atoms into the result tuple. 

For now we'll declare our predicates by specifying their data type and arity.

```cpp
Predicate<int, 2> head(dl); /* head/2 */
Predicate<int, 1> foo(dl);  /* foo/1  */
Predicate<int, 1> bar(dl);  /* bar/1  */
```

Next we can write our rule using our predicates and our variables

```cpp
DL_RULE(dl, (VAR1, VAR2), head(VAR1, VAR2) <= foo(VAR1), bar(VAR2));
```

And now we can solve this to fixpoint:

```cpp
dl.solve();
```

But we haven't inserted any facts, so this won't do anything yet. In datalog we might write facts like this
```
FOO(1).
FOO(2).

BAR(1).
BAR(2).
```

In Dartfrog we assert a list of facts for each predicate instead:

```cpp
foo.insert(rel({{1}, {2}}));
bar.insert(rel({{1}, {2}}));
```

Now after we run `dl.solve()` we can look at the `head` predicate to see the cross-product in the IDB:

```cpp
auto results = head.extract();
ASSERT_EQ(results, {{1, 1}, {1, 2}, {2, 1}, {2, 2}});
```

If our rule was an equi-join instead like `head(VAR1, VAR2, VAR3) :- foo(VAR1, VAR2), bar(VAR2, VAR3).`, dartfrog would join across the shared VAR2 in both atoms. `make_reindexed` can be used to tell the engine to automatically build secondary indices to perform these kinds of equijoins faster in exchange for more memory.

Negation is handled by applying the `!` operator on the relevant atom.

```cpp
DL_RULE(dl, (VAR1, VAR2), head(VAR1, VAR2) <= foo(VAR1), !bar(VAR2));
```

You can use filter expressions as well:

```cpp
DL_RULE(dl, (VAR1, VAR2),
        	head(VAR1, VAR2) <=
                foo(VAR1),
                bar(VAR2),
     			VAR2 > 1
)
    
// Or if you need a more complicated filter
    
DL_RULE(dl, (VAR1, VAR2),
     	head(VAR1, VAR2) <=
                foo(VAR1),
                bar(VAR2),
                where<VAR2>([](int var2) {
                    return var2 > 1;
                }))
```

and one aggregate per rule:

```cpp
DL_RULE(dl, (VAR1, VAR2),
        	head(VAR1, VAR2) <=
                foo(VAR1),
                bar(VAR2),
                VAR2 > 1,
                group_by<VAR1>([](std::span<const int> values) {
                    return std::accumulate(values.begin(), values.end(), 0);
                }))
```



## Performance

>  [!NOTE]
>
> Measurement graphs pending

Dartfrog is extremely fast. Faster than Souffle in most cases, and competitive with or exceeding Ascent in benchmarks, using less memory.

Dartfrog is also an unintentional compiler stress test because it does query planning at compile time. Expect large dartfrog programs (i.e. hundreds of rules) to take several minutes to compile.



