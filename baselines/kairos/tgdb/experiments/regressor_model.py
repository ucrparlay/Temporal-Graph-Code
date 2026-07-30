import graphviz
import pandas as pd
import numpy as np
from sklearn.tree import DecisionTreeRegressor
from sklearn.tree import export_graphviz
from sklearn.model_selection import train_test_split
from sklearn.metrics import mean_squared_error, r2_score


# Extracts the rules from a decision tree model.
def extract_rules(tree, feature_names):
    rules_list = []

    def traverse_tree(node, current_rule):
        if tree.children_left[node] == tree.children_right[node]:  # Leaf node
            rules_list.append((current_rule, tree.value[node][0, 0]))
            return

        # Left child
        left_child = tree.children_left[node]
        left_rule = current_rule + [
            (feature_names[tree.feature[node]], '<=', tree.threshold[node])
        ]
        traverse_tree(left_child, left_rule)

        # Right child
        right_child = tree.children_right[node]
        right_rule = current_rule + [
            (feature_names[tree.feature[node]], '>', tree.threshold[node])
        ]
        traverse_tree(right_child, right_rule)

    traverse_tree(
        0, [])  # Start with the root node (node 0) and an empty rule set
    return rules_list


# Saves the decision tree model as a PNG file.
def save_decision_tree(model, feature_names, filename="decision_tree.png"):
    dot_data = export_graphviz(model,
                               out_file=None,
                               feature_names=feature_names,
                               class_names=True,
                               filled=True,
                               rounded=True,
                               special_characters=True)
    graph = graphviz.Source(dot_data)
    graph.format = "png"
    graph.render(filename, view=False)
    print("Decision tree saved as", filename)


# Read the CSV file
f = 'vtune/csv-intel_sdp-microbench/TGER_query_parallel_simplfied-varying_elemsperleaf-LR.csv'
data = pd.read_csv(f)

# Define the independent variables (X) and the dependent variable (y)
X = data[["idx_size", "window_size", "elems_per_leaf", "height"]]
y = data["runtime"]

# Split the data into training and testing sets
X_train, X_test, y_train, y_test = train_test_split(X,
                                                    y,
                                                    test_size=0.2,
                                                    random_state=42)

# Create and train the decision tree model
model = DecisionTreeRegressor(random_state=31337, max_depth=5)
model.fit(X_train, y_train)

# Make predictions on the test set
y_pred = model.predict(X_test)

# Evaluate the model performance
mse = mean_squared_error(y_test, y_pred)
rmse = np.sqrt(mse)
r2 = r2_score(y_test, y_pred)

# Calculate the variance of the dependent variable
y_variance = np.var(y)

print("Mean Squared Error:", mse)
print("Root Mean Squared Error:", rmse)
print("R2 Score:", r2)
print("Variance of the dependent variable:", y_variance)

# Compare RMSE to the standard deviation of the dependent variable
y_std = np.std(y)
print("Standard Deviation of the dependent variable:", y_std)

# Compare R2 score to a simple baseline model
baseline_pred = np.mean(y_train)
baseline_mse = mean_squared_error(y_test, np.full(y_test.shape, baseline_pred))
baseline_r2 = r2_score(y_test, np.full(y_test.shape, baseline_pred))
print("Baseline Mean Squared Error:", baseline_mse)
print("Baseline R2 Score:", baseline_r2)

# Save the decision tree model as a PNG file.
save_decision_tree(model, X.columns)

# Extract the rules from the decision tree model.
rules = extract_rules(model.tree_, X.columns)
print("Rules extracted from the decision tree model:")
for rule, prediction in rules:
    print(rule, "=>", prediction)
